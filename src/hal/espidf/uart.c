/**
 * @file uart.c
 * @brief ESP-IDF UART HAL implementation with byte-mode IRQs and FIFO-threshold
 *        / receive-timeout buffered RX + FIFO-burst async TX (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/uart_engine.h"
#include "intr.h"
#include "pin_route.h"

#include <embr/hal/uart.h>

/* ==== System Includes ===================================================== */
#include <driver/uart.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <hal/uart_ll.h>
#include <soc/uart_periph.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/** @brief TX-empty fires while fewer bytes than this wait in the TX FIFO. */
#define ESPIDF_UART_TXFIFO_EMPTY_THR (8U)
/** @brief Buffered RX FIFO threshold (half of the 128-byte HW FIFO). */
#define ESPIDF_UART_RXFIFO_FULL_THR (64U)
/** @brief Receive timeout in character times for pause detection. */
#define ESPIDF_UART_RX_TOUT_CHARS (4U)

#define ESPIDF_UART_RX_INTR_MASK                                               \
    ((uint32_t)UART_INTR_RXFIFO_FULL | (uint32_t)UART_INTR_RXFIFO_OVF |        \
     (uint32_t)UART_INTR_RXFIFO_TOUT)

/* ==== Internal Types ====================================================== */

typedef struct espIdfUart
{
    embrHalUartEngine_t
                engine; /**< First: the engine\'s context is this struct. */
    uart_port_t port;
    uart_dev_t *pDev;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
    volatile bool          bRxIrq;
    volatile bool          bTxIrq;
    bool                   bRxLost; /**< From the interrupt to s_rxTake(). */
    const uint8_t         *pTx;     /**< What is still to go into the FIFO. */
    uint32_t               txLeft;
    bool                   bTxRunning; /**< Its interrupt is still to come. */
} espIdfUart_t;

_Static_assert(
    sizeof(espIdfUart_t) <= EMBR_HAL_UART_STORAGE_SIZE,
    "EMBR_HAL_UART_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfUart_t) <= 8U,
    "espIdfUart_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalUartObj_t, storage) % 8U) == 0U,
    "embrHalUartObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool s_mapUart(embrHalUartId_t id, uart_port_t *pPort);
static void s_uartIsr(void *pArg);
static void s_takeBytes(espIdfUart_t *pHw);
static void s_fill(espIdfUart_t *pHw);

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

static const embrHalUartOps_t espIdfUartOps = {
    .enableRxIrq      = s_uartEnableRxIrq,
    .setTxIrq         = s_uartSetTxIrq,
    .transmitBlocking = s_uartTransmitBlocking,
    .writeByteIsr     = s_uartWriteByteIsr,
    .startTransmit    = embrHalUartEngineStartTransmit,
    .cancelTransmit   = embrHalUartEngineCancelTransmit,
    .startReceive     = embrHalUartEngineStartReceive,
    .receive          = embrHalUartEngineReceive,
    .takeOverrun      = embrHalUartEngineTakeOverrun,
    .stopReceive      = embrHalUartEngineStopReceive,
};

/* ==== Static Variables ==================================================== */

static intr_handle_t s_intr[UART_NUM_MAX];

/* ==== Public Function Implementations ===================================== */

bool
embrHalUartCreate
(
    embrHalUartObj_t          *pObj,
    const embrHalUartConfig_t *pCfg
)
{
    uart_port_t port = UART_NUM_0;
    if (pObj == NULL || pCfg == NULL || !s_mapUart(pCfg->uart, &port) ||
        !embrHalEspIdfPinIsValid(pCfg->pinTx) ||
        !embrHalEspIdfPinIsValid(pCfg->pinRx))
    {
        return false;
    }

    embrHalEspIdfIntrClose(&s_intr[port]);
    espIdfUart_t *pHw = (espIdfUart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->port      = port;
    pHw->pDev      = UART_LL_GET_HW(port);
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;
    embrHalUartEngineInit(&pHw->engine, &kPort, pCfg);

    const uart_config_t uartCfg = {
        .baud_rate  = (int)pCfg->baudrate,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    if (uart_param_config(port, &uartCfg) != ESP_OK ||
        uart_set_pin(
            port, (int)embrHalPinNumber(pCfg->pinTx),
            (int)embrHalPinNumber(pCfg->pinRx), UART_PIN_NO_CHANGE,
            UART_PIN_NO_CHANGE
        ) != ESP_OK)
    {
        return false;
    }

    // Pulled up, so that an open line reads as idle.
    if (!embrHalEspIdfPinTune(
            pCfg->pinTx, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ) ||
        !embrHalEspIdfPinTune(
            pCfg->pinRx, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }

    uart_ll_disable_intr_mask(pHw->pDev, UINT32_MAX);
    uart_ll_clr_intsts_mask(pHw->pDev, UINT32_MAX);
    uart_ll_set_rxfifo_full_thr(pHw->pDev, 1U);
    uart_ll_set_txfifo_empty_thr(pHw->pDev, ESPIDF_UART_TXFIFO_EMPTY_THR);

    if (!embrHalEspIdfIntrOpen(
            &s_intr[port], uart_periph_signal[port].irq,
            embrHalEspIdfIntrFlags(pCfg->irqPrio), s_uartIsr, pObj
        ))
    {
        return false;
    }

    pObj->iface.pOps = &espIdfUartOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);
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
    espIdfUart_t *pHw = (espIdfUart_t *)pObj->iface.pCtx;
    if (pHw->pDev == NULL)
    {
        return;
    }

    const uint32_t status = uart_ll_get_intsts_mask(pHw->pDev);
    if ((status & ESPIDF_UART_RX_INTR_MASK) != 0U)
    {
        if (embrHalUartEngineIsReceiving(&pHw->engine))
        {
            if ((status & (uint32_t)UART_INTR_RXFIFO_OVF) != 0U)
            {
                uart_ll_clr_intsts_mask(
                    pHw->pDev, (uint32_t)UART_INTR_RXFIFO_OVF
                );
                pHw->bRxLost = true;
            }
            embrHalUartEngineRxInterrupt(
                &pHw->engine, (status & (uint32_t)UART_INTR_RXFIFO_TOUT) != 0U
            );
        }
        else
        {
            s_takeBytes(pHw);
        }
        // Not an overrun that came meanwhile.
        uart_ll_clr_intsts_mask(pHw->pDev, status & ESPIDF_UART_RX_INTR_MASK);
    }

    if ((status & (uint32_t)UART_INTR_TXFIFO_EMPTY) != 0U)
    {
        uart_ll_clr_intsts_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
        embrHalUartEngineTxInterrupt(&pHw->engine);
        const uint32_t state = embrHalChipLock();
        const bool     bByte = pHw->bTxIrq && pHw->txEmptyCb != NULL;
        if (!bByte && !pHw->bTxRunning)
        {
            uart_ll_disable_intr_mask(
                pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY
            );
        }
        embrHalChipUnlock(state);
        if (bByte)
        {
            pHw->txEmptyCb(pHw->pCbCtx);
        }
    }

    /* Anything else (break, frame or parity errors) is acknowledged. */
    const uint32_t other =
        status & ~(ESPIDF_UART_RX_INTR_MASK | (uint32_t)UART_INTR_TXFIFO_EMPTY);
    if (other != 0U)
    {
        uart_ll_clr_intsts_mask(pHw->pDev, other);
    }
}

void
embrHalUartDmaTxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj;
}

void
embrHalUartDmaRxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    (void)pObj;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_mapUart
(
    embrHalUartId_t id,
    uart_port_t    *pPort
)
{
    switch (id)
    {
        case EMBR_HAL_UART_0: *pPort = UART_NUM_0; return true;
        case EMBR_HAL_UART_1: *pPort = UART_NUM_1; return true;
#if SOC_UART_HP_NUM > 2
        case EMBR_HAL_UART_2: *pPort = UART_NUM_2; return true;
#endif
        default: return false;
    }
}

static void
s_uartIsr
(
    void *pArg
)
{
    embrHalUartIrqHandler((embrHalUartObj_t *)pArg);
}

static bool
s_uartEnableRxIrq
(
    void *pCtx
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    if (pHw == NULL || pHw->pDev == NULL)
    {
        return false;
    }
    (void)embrHalChipLock();
    pHw->bRxIrq = true;
    uart_ll_set_rxfifo_full_thr(pHw->pDev, 1U);
    uart_ll_clr_intsts_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    uart_ll_ena_intr_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    embrHalChipUnlock(0U);
    return true;
}

static void
s_uartSetTxIrq
(
    void *pCtx,
    bool  bEnable
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    if (pHw == NULL || pHw->pDev == NULL)
    {
        return;
    }
    (void)embrHalChipLock();
    pHw->bTxIrq = bEnable;
    if (bEnable)
    {
        uart_ll_ena_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
    }
    else
    {
        uart_ll_disable_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
    }
    embrHalChipUnlock(0U);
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
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    if (pHw == NULL || pHw->pDev == NULL || pData == NULL || len == 0U ||
        !embrHalUartEngineBeginTransmit(&pHw->engine))
    {
        return false;
    }

    const int64_t start = esp_timer_get_time();
    uint32_t      sent  = 0U;
    bool          bOk   = true;
    while (sent < (uint32_t)len)
    {
        uint32_t room = uart_ll_get_txfifo_len(pHw->pDev);
        if (room == 0U)
        {
            if (timeoutMs != UINT32_MAX &&
                (esp_timer_get_time() - start) > ((int64_t)timeoutMs * 1000LL))
            {
                bOk = false;
                break;
            }
            continue;
        }
        if (room > ((uint32_t)len - sent))
        {
            room = (uint32_t)len - sent;
        }
        uart_ll_write_txfifo(pHw->pDev, &pData[sent], room);
        sent += room;
    }
    embrHalUartEngineEndTransmit(&pHw->engine);
    return bOk;
}

static void
s_uartWriteByteIsr
(
    void   *pCtx,
    uint8_t byte
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    if (pHw != NULL && pHw->pDev != NULL)
    {
        uart_ll_write_txfifo(pHw->pDev, &byte, 1U);
    }
}

/** @brief For the program that takes each byte itself. */
static void
s_takeBytes
(
    espIdfUart_t *pHw
)
{
    for (uint32_t left = uart_ll_get_rxfifo_len(pHw->pDev); left != 0U; --left)
    {
        uint8_t byte = 0U;
        uart_ll_read_rxfifo(pHw->pDev, &byte, 1U);
        if (pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }
}

/* ==== Static Functions: Under the Engine's Lock =========================== */

/** @brief As much into the FIFO as there is room for. */
static void
s_fill
(
    espIdfUart_t *pHw
)
{
    const uint32_t room = uart_ll_get_txfifo_len(pHw->pDev);
    const uint32_t len  = pHw->txLeft < room ? pHw->txLeft : room;
    uart_ll_write_txfifo(pHw->pDev, pHw->pTx, len);
    pHw->pTx    += len;
    pHw->txLeft -= len;
}

static bool
s_txStart
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    pHw->pTx          = pData;
    pHw->txLeft       = len;
    pHw->bTxRunning   = true;
    s_fill(pHw);
    // Also if all of it is in the FIFO by now: the callback comes from the interrupt.
    uart_ll_ena_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
    return true;
}

static bool
s_txIsOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    if (pHw->txLeft != 0U)
    {
        s_fill(pHw);
        return false; // The next interrupt says that these have gone
    }
    pHw->bTxRunning = false;
    *pStatus        = EMBR_HAL_OK;
    return true;
}

static void
s_txStop
(
    void *pCtx
)
{
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    pHw->txLeft       = 0U;
    pHw->bTxRunning   = false;
    if (!pHw->bTxIrq)
    {
        uart_ll_disable_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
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
    espIdfUart_t *pHw = (espIdfUart_t *)pCtx;
    pHw->bRxLost      = false;
    uart_ll_rxfifo_rst(pHw->pDev);
    uart_ll_set_rxfifo_full_thr(pHw->pDev, ESPIDF_UART_RXFIFO_FULL_THR);
    uart_ll_set_rx_tout(pHw->pDev, ESPIDF_UART_RX_TOUT_CHARS);
    uart_ll_clr_intsts_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    uart_ll_ena_intr_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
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
    espIdfUart_t  *pHw  = (espIdfUart_t *)pCtx;
    const uint32_t come = uart_ll_get_rxfifo_len(pHw->pDev);
    const uint32_t kept = bAll || come == 0U ? 0U : 1U;
    for (uint32_t left = come - kept; left != 0U; --left)
    {
        uint8_t byte = 0U;
        uart_ll_read_rxfifo(pHw->pDev, &byte, 1U);
        embrHalUartEngineStore(&pHw->engine, byte);
    }
    *pbLost      = pHw->bRxLost;
    pHw->bRxLost = false;
    return 0U;
}

static void
s_rxStop
(
    void *pCtx
)
{
    const espIdfUart_t *pHw = (const espIdfUart_t *)pCtx;
    uart_ll_disable_intr_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    uart_ll_clr_intsts_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
}
