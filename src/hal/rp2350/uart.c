/**
 * @file uart.c
 * @brief RP2350 UART HAL implementation (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/uart.h>

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/sync.h>
#include <hardware/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Uart
{
    uart_inst_t           *pUart;
    uint32_t               irqNum;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
    volatile bool          bRxIrq;
    volatile bool          bTxIrq;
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

/* ==== Forward Declarations ================================================ */

static uart_inst_t *
s_mapUart(embrHalUartId_t id, uint32_t *pIdx, uint32_t *pIrq);
static void s_uart0Irq(void);
static void s_uart1Irq(void);
static bool s_uartEnableRxIrq(void *pCtx);
static void s_uartSetTxIrq(void *pCtx, bool bEnable);
static bool s_uartTransmitBlocking(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static void s_uartWriteByteIsr(void *pCtx, uint8_t byte);

/* ==== Static Constants ==================================================== */

static const embrHalUartOps_t rp2350UartOps = {
    .enableRxIrq      = s_uartEnableRxIrq,
    .setTxIrq         = s_uartSetTxIrq,
    .transmitBlocking = s_uartTransmitBlocking,
    .writeByteIsr     = s_uartWriteByteIsr,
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

    embrHalGpioAfPin_t txPin = pCfg->pinTx;
    embrHalGpioAfPin_t rxPin = pCfg->pinRx;
    if (txPin.alternate == 0U)
    {
        txPin.alternate = (uint8_t)GPIO_FUNC_UART;
    }
    if (rxPin.alternate == 0U)
    {
        rxPin.alternate = (uint8_t)GPIO_FUNC_UART;
    }
    if (!embrHalGpioConfigureAf(&txPin) || !embrHalGpioConfigureAf(&rxPin))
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

    (void)uart_init(pUart, pCfg->baudrate);
    uart_set_hw_flow(pUart, false, false);
    uart_set_format(pUart, 8U, 1U, UART_PARITY_NONE);
    uart_set_fifo_enabled(pUart, false);
    uart_set_irq_enables(pUart, false, false);

    pObj->iface.pOps = &rp2350UartOps;
    pObj->iface.pCtx = pHw;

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

    while (uart_is_readable(pHw->pUart))
    {
        const uint8_t byte = (uint8_t)uart_getc(pHw->pUart);
        if (pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }

    if (pHw->bTxIrq && uart_is_writable(pHw->pUart))
    {
        if (pHw->txEmptyCb != NULL)
        {
            pHw->txEmptyCb(pHw->pCbCtx);
        }
        else
        {
            const uint32_t saved = save_and_disable_interrupts();
            pHw->bTxIrq          = false;
            uart_set_irq_enables(pHw->pUart, pHw->bRxIrq, false);
            restore_interrupts(saved);
        }
    }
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
    const uint32_t saved = save_and_disable_interrupts();
    pHw->bRxIrq          = true;
    uart_set_irq_enables(pHw->pUart, true, pHw->bTxIrq);
    restore_interrupts(saved);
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
    const uint32_t saved = save_and_disable_interrupts();
    pHw->bTxIrq          = bEnable;
    uart_set_irq_enables(pHw->pUart, pHw->bRxIrq, bEnable);
    restore_interrupts(saved);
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
    (void)timeoutMs;
    rp2350Uart_t *pHw = (rp2350Uart_t *)pCtx;
    if (pHw == NULL || pHw->pUart == NULL || pData == NULL || len == 0U)
    {
        return false;
    }
    uart_write_blocking(pHw->pUart, pData, len);
    return true;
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
