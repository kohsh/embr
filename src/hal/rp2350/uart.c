/**
 * @file uart.c
 * @brief RP2350 PL011 UART HAL implementation with byte-mode IRQs and DMA TX /
 *        FIFO-threshold DMA + receive-timeout RX (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/uart_engine.h"
#include "pin_route.h"

#include <embr/hal/system.h>
#include <embr/hal/uart.h>

/* ==== System Includes ===================================================== */
#include <hardware/dma.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/sync.h>
#include <hardware/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief The receive FIFO interrupts when it is half full: 16 of 32 bytes. */
#define RX_FIFO_LEVEL       2UL
#define RX_FIFO_LEVEL_BYTES 16U

#define RX_INTERRUPTS                                                          \
    (UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS |                       \
     UART_UARTIMSC_OEIM_BITS)

/* ==== Internal Types ====================================================== */

typedef struct rp2350Uart
{
    embrHalUartEngine_t
                 engine; /**< First: the engine\'s context is this struct. */
    uart_inst_t *pUart;
    uint32_t     irqNum;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
    volatile bool          bTxIrq;
    int                   *pTxDma; /**< In s_txDma. */
} rp2350Uart_t;

_Static_assert(
    sizeof(rp2350Uart_t) <= EMBR_HAL_UART_STORAGE_SIZE,
    "EMBR_HAL_UART_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350Uart_t) <= 8U,
    "rp2350Uart_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalUartObj_t, storage) % 8U) == 0U,
    "embrHalUartObj_t.storage must be 8-byte aligned"
);

/* ==== Private Variables =================================================== */

static embrHalUartObj_t *s_uartOwners[2] = {NULL, NULL};
/** @brief The DMA channel of each, claimed for its first transfer; negative before. */
static int  s_txDma[2]           = {-1, -1};
static bool s_bDmaIrq1Registered = false;

/* ==== Forward Declarations ================================================ */

static uart_inst_t *
s_mapUart(embrHalUartId_t id, uint32_t *pIdx, uint32_t *pIrq);
static void s_uart0Irq(void);
static void s_uart1Irq(void);
static void s_dmaIrq1Handler(void);
static void s_ensureDmaIrq1(void);
static void s_takeBytes(rp2350Uart_t *pHw);
static void s_useFifo(const rp2350Uart_t *pHw, bool bUse);
static embrHalStatus_t
s_uartStartReceive(void *pCtx, uint8_t *pRing, uint16_t ringBytes);

static bool     s_txStart(void *pCtx, const uint8_t *pData, uint16_t len);
static bool     s_txIsOver(void *pCtx, embrHalStatus_t *pStatus);
static void     s_txStop(void *pCtx);
static bool     s_rxStart(void *pCtx, uint8_t *pRing, uint16_t ringBytes);
static uint32_t s_rxTake(void *pCtx, bool bAll, bool *pbLost);
static void     s_rxStop(void *pCtx);
static bool     s_uartEnableRxIrq(void *pCtx);
static void     s_uartSetTxIrq(void *pCtx, bool bEnable);
static bool     s_uartTransmitBlocking(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static void s_uartWriteByteIsr(void *pCtx, uint8_t byte);

/* ==== Static Constants ==================================================== */

static const embrHalUartPort_t kPort = {
    .pIrq     = &embrHalChipIrqPort,
    .txStart  = s_txStart,
    .txIsOver = s_txIsOver,
    .txStop   = s_txStop,
    .rxStart  = s_rxStart,
    .rxTake   = s_rxTake,
    .rxStop   = s_rxStop,
};

static const embrHalUartOps_t rp2350UartOps = {
    .enableRxIrq      = s_uartEnableRxIrq,
    .setTxIrq         = s_uartSetTxIrq,
    .transmitBlocking = s_uartTransmitBlocking,
    .writeByteIsr     = s_uartWriteByteIsr,
    .startTransmit    = embrHalUartEngineStartTransmit,
    .cancelTransmit   = embrHalUartEngineCancelTransmit,
    .startReceive     = s_uartStartReceive,
    .receive          = embrHalUartEngineReceive,
    .takeOverrun      = embrHalUartEngineTakeOverrun,
    .stopReceive      = embrHalUartEngineStopReceive,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalUartCreate
(
    embrHalUartObj_t          *pObj,
    const embrHalUartConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    uint32_t     idx    = 0U;
    uint32_t     irqNum = 0U;
    uart_inst_t *pUart  = s_mapUart(pCfg->uart, &idx, &irqNum);
    if (pUart == NULL)
    {
        return false;
    }

    // Pulled up, so that an open line reads as idle.
    if (!embrHalRp2350PinRoute(
            pCfg->pinTx, GPIO_FUNC_UART, EMBR_HAL_GPIO_PULL_UP
        ) ||
        !embrHalRp2350PinRoute(
            pCfg->pinRx, GPIO_FUNC_UART, EMBR_HAL_GPIO_PULL_UP
        ))
    {
        return false;
    }

    rp2350Uart_t *pHw = (rp2350Uart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pUart     = pUart;
    pHw->irqNum    = irqNum;
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;
    pHw->pTxDma    = &s_txDma[idx];
    embrHalUartEngineInit(&pHw->engine, &kPort, pCfg);

    (void)uart_init(pUart, pCfg->baudrate);
    uart_set_hw_flow(pUart, false, false);
    uart_set_format(pUart, 8U, 1U, UART_PARITY_NONE);
    uart_set_fifo_enabled(pUart, false);
    uart_set_irq_enables(pUart, false, false);

    pObj->iface.pOps = &rp2350UartOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);

    s_uartOwners[idx] = pObj;
    irq_set_exclusive_handler(irqNum, (idx == 0U) ? s_uart0Irq : s_uart1Irq);
    irq_set_enabled(irqNum, true);

    return true;
}

void
embrHalUartIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    rp2350Uart_t *pHw = (rp2350Uart_t *)pObj->iface.pCtx;
    if (pHw->pUart == NULL)
    {
        return;
    }

    if (embrHalUartEngineIsReceiving(&pHw->engine))
    {
        // The line has paused if bytes wait that are too few for the FIFO's level.
        const uint32_t status = uart_get_hw(pHw->pUart)->mis;
        embrHalUartEngineRxInterrupt(
            &pHw->engine, (status & UART_UARTMIS_RTMIS_BITS) != 0U
        );
    }
    else
    {
        s_takeBytes(pHw);
    }

    // As many as fit: the FIFO interrupts when it drains to its level, so it has to
    // get above that.
    while (pHw->bTxIrq && uart_is_writable(pHw->pUart))
    {
        if (pHw->txEmptyCb != NULL)
        {
            pHw->txEmptyCb(pHw->pCbCtx);
        }
        else
        {
            const uint32_t saved = embrHalChipLock();
            pHw->bTxIrq          = false;
            hw_clear_bits(
                &uart_get_hw(pHw->pUart)->imsc, UART_UARTIMSC_TXIM_BITS
            );
            embrHalChipUnlock(saved);
        }
    }
}

void
embrHalUartDmaTxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    if (pObj != NULL && pObj->iface.pCtx != NULL)
    {
        embrHalUartEngineTxInterrupt((embrHalUartEngine_t *)pObj->iface.pCtx);
    }
}

void
embrHalUartDmaRxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj; // Its FIFO is long enough without DMA
}

/* ==== Static Function Implementations ===================================== */

static uart_inst_t *
s_mapUart
(
    embrHalUartId_t id,
    uint32_t       *pIdx,
    uint32_t       *pIrq
)
{
    switch (id)
    {
        case EMBR_HAL_UART_0:
            *pIdx = 0U;
            *pIrq = UART0_IRQ;
            return uart0;
        case EMBR_HAL_UART_1:
            *pIdx = 1U;
            *pIrq = UART1_IRQ;
            return uart1;
        default: return NULL;
    }
}

static void
s_uart0Irq
(
    void
)
{
    embrHalUartIrqHandler(s_uartOwners[0]);
}

static void
s_uart1Irq
(
    void
)
{
    embrHalUartIrqHandler(s_uartOwners[1]);
}

static void
s_dmaIrq1Handler
(
    void
)
{
    for (size_t i = 0U; i < 2U; ++i)
    {
        if (s_uartOwners[i] != NULL)
        {
            embrHalUartDmaTxIrqHandler(s_uartOwners[i]);
        }
    }
}

static void
s_ensureDmaIrq1
(
    void
)
{
    if (!s_bDmaIrq1Registered)
    {
        s_bDmaIrq1Registered = true;
        irq_add_shared_handler(
            DMA_IRQ_1, s_dmaIrq1Handler,
            PICO_SHARED_IRQ_HANDLER_DEFAULT_ORDER_PRIORITY
        );
        irq_set_enabled(DMA_IRQ_1, true);
    }
}

static bool
s_uartEnableRxIrq
(
    void *pCtx
)
{
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (pHw == NULL || pHw->pUart == NULL)
    {
        return false;
    }
    s_useFifo(pHw, false); // An interrupt for each byte
    const uint32_t saved = embrHalChipLock();
    hw_set_bits(
        &uart_get_hw(pHw->pUart)->imsc,
        UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS
    );
    embrHalChipUnlock(saved);
    return true;
}

static void
s_uartSetTxIrq
(
    void *pCtx,
    bool  bEnable
)
{
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (pHw == NULL || pHw->pUart == NULL)
    {
        return;
    }
    const uint32_t saved = embrHalChipLock();
    pHw->bTxIrq          = bEnable;
    if (bEnable)
    {
        hw_set_bits(&uart_get_hw(pHw->pUart)->imsc, UART_UARTIMSC_TXIM_BITS);
        // The UART interrupts when a byte has left, but not for the first one
        // (RP2350 datasheet 12.1.6.3).
        irq_set_pending(pHw->irqNum);
    }
    else
    {
        hw_clear_bits(&uart_get_hw(pHw->pUart)->imsc, UART_UARTIMSC_TXIM_BITS);
    }
    embrHalChipUnlock(saved);
}

static bool
s_uartTransmitBlocking
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
)
{
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (pHw == NULL || pHw->pUart == NULL || pData == NULL || len == 0U ||
        !embrHalUartEngineBeginTransmit(&pHw->engine))
    {
        return false;
    }
    const uint32_t startMs = embrHalSystemGetTickMs();
    uint16_t       sent    = 0U;
    while (sent < len)
    {
        if (uart_is_writable(pHw->pUart))
        {
            uart_putc_raw(pHw->pUart, (char)pData[sent]);
            ++sent;
        }
        else if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
                 (embrHalSystemGetTickMs() - startMs) > timeoutMs)
        {
            break;
        }
    }
    embrHalUartEngineEndTransmit(&pHw->engine);
    return sent == len;
}

static void
s_uartWriteByteIsr
(
    void   *pCtx,
    uint8_t byte
)
{
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (pHw != NULL && pHw->pUart != NULL)
    {
        uart_putc_raw(pHw->pUart, (char)byte);
    }
}

/** @brief For the program that takes each byte itself. */
static void
s_takeBytes
(
    rp2350Uart_t *pHw
)
{
    while (uart_is_readable(pHw->pUart))
    {
        const uint8_t byte = (uint8_t)uart_getc(pHw->pUart);
        if (pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }
}

/** @brief Turns both FIFOs on or off, which waits for the byte on the wire. */
static void
s_useFifo
(
    const rp2350Uart_t *pHw,
    bool                bUse
)
{
    const uint32_t lcr = uart_get_hw(pHw->pUart)->lcr_h;
    if (((lcr & UART_UARTLCR_H_FEN_BITS) != 0U) != bUse)
    {
        uart_set_fifo_enabled(pHw->pUart, bUse);
    }
}

static embrHalStatus_t
s_uartStartReceive
(
    void    *pCtx,
    uint8_t *pRing,
    uint16_t ringBytes
)
{
    s_useFifo((const rp2350Uart_t *)pCtx, true); // Not with interrupts off
    return embrHalUartEngineStartReceive(pCtx, pRing, ringBytes);
}

/* ==== Static Functions: Under the Engine's Lock =========================== */

static bool
s_txStart
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (*pHw->pTxDma < 0)
    {
        *pHw->pTxDma = dma_claim_unused_channel(false);
        if (*pHw->pTxDma < 0)
        {
            return false;
        }
        s_ensureDmaIrq1();
    }
    const uint32_t     channel = (uint32_t)*pHw->pTxDma;
    dma_channel_config config  = dma_channel_get_default_config(channel);
    channel_config_set_transfer_data_size(&config, DMA_SIZE_8);
    channel_config_set_read_increment(&config, true);
    channel_config_set_write_increment(&config, false);
    channel_config_set_dreq(&config, uart_get_dreq(pHw->pUart, true));
    dma_channel_acknowledge_irq1(channel);
    dma_channel_set_irq1_enabled(channel, true);
    hw_set_bits(&uart_get_hw(pHw->pUart)->dmacr, UART_UARTDMACR_TXDMAE_BITS);
    dma_channel_configure(
        channel, &config, &uart_get_hw(pHw->pUart)->dr, pData, len, true
    );
    return true;
}

static bool
s_txIsOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    const rp2350Uart_t *pHw = (const rp2350Uart_t *)pCtx;
    if (!dma_channel_get_irq1_status((uint32_t)*pHw->pTxDma))
    {
        return false;
    }
    dma_channel_acknowledge_irq1((uint32_t)*pHw->pTxDma);
    *pStatus = EMBR_HAL_OK;
    return true;
}

static void
s_txStop
(
    void *pCtx
)
{
    const rp2350Uart_t *pHw = (const rp2350Uart_t *)pCtx;
    if (*pHw->pTxDma >= 0)
    {
        hw_clear_bits(
            &uart_get_hw(pHw->pUart)->dmacr, UART_UARTDMACR_TXDMAE_BITS
        );
        dma_channel_abort((uint32_t)*pHw->pTxDma);
        dma_channel_acknowledge_irq1((uint32_t)*pHw->pTxDma);
    }
}

static bool
s_rxStart
(
    void    *pCtx,
    uint8_t *pRing,
    uint16_t ringBytes
)
{
    (void)pRing;
    (void)ringBytes;
    const rp2350Uart_t *pHw   = (const rp2350Uart_t *)pCtx;
    uart_hw_t          *pRegs = uart_get_hw(pHw->pUart);
    hw_write_masked(
        &pRegs->ifls, RX_FIFO_LEVEL << UART_UARTIFLS_RXIFLSEL_LSB,
        UART_UARTIFLS_RXIFLSEL_BITS
    );
    pRegs->icr = RX_INTERRUPTS;
    hw_set_bits(&pRegs->imsc, RX_INTERRUPTS);
    return true;
}

static uint32_t
s_rxTake
(
    void *pCtx,
    bool  bAll,
    bool *pbLost
)
{
    rp2350Uart_t *pHw   = (rp2350Uart_t *)pCtx;
    uart_hw_t    *pRegs = uart_get_hw(pHw->pUart);
    *pbLost             = (pRegs->ris & UART_UARTRIS_OERIS_BITS) != 0U;
    uint32_t limit      = UINT32_MAX;
    if (!bAll)
    {
        const bool bLevel = (pRegs->ris & UART_UARTRIS_RXRIS_BITS) != 0U;
        limit             = bLevel ? RX_FIFO_LEVEL_BYTES - 1U : 0U;
    }
    for (; limit != 0U && uart_is_readable(pHw->pUart); --limit)
    {
        embrHalUartEngineStore(&pHw->engine, (uint8_t)uart_getc(pHw->pUart));
    }
    pRegs->icr = UART_UARTICR_RTIC_BITS | UART_UARTICR_OEIC_BITS;
    return 0U;
}

static void
s_rxStop
(
    void *pCtx
)
{
    const rp2350Uart_t *pHw   = (const rp2350Uart_t *)pCtx;
    uart_hw_t          *pRegs = uart_get_hw(pHw->pUart);
    hw_clear_bits(&pRegs->imsc, RX_INTERRUPTS);
    pRegs->icr = RX_INTERRUPTS;
}
