/**
 * @file uart.c
 * @brief ESP-IDF UART HAL implementation (opaque handle).
 *
 * The UART driver configures the port (baud, 8N1, pins through the GPIO
 * matrix) but its buffered ISR is not installed: this backend owns the
 * port's interrupt and the FIFOs, so received bytes and TX-empty events
 * reach the interface's callbacks one at a time in ISR context, as on the
 * other backends. `EMBR_HAL_UART_0/1/2` are UART0..2; `irqPrio` maps an
 * NVIC-style priority (lower is more urgent) to ESP interrupt levels 3..1.
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/uart.h>

/* ==== System Includes ===================================================== */
#include <driver/uart.h>
#include <esp_intr_alloc.h>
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

#define ESPIDF_UART_RX_INTR_MASK                                               \
    ((uint32_t)UART_INTR_RXFIFO_FULL | (uint32_t)UART_INTR_RXFIFO_OVF |        \
     (uint32_t)UART_INTR_RXFIFO_TOUT)

/* ==== Internal Types ====================================================== */

typedef struct espIdfUart
{
    uart_port_t            port;
    uart_dev_t            *pDev;
    intr_handle_t          intr;
    portMUX_TYPE           lock;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
    volatile bool          bRxIrq;
    volatile bool          bTxIrq;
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
static int  s_intrFlags(uint32_t irqPrio);
static void s_uartIsr(void *pArg);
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

static const embrHalUartOps_t espIdfUartOps = {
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
    uart_port_t port = UART_NUM_0;
    if (pObj == NULL || pCfg == NULL || !s_mapUart(pCfg->uart, &port) ||
        !embrHalEspIdfPinIsValid(pCfg->pinTx) ||
        !embrHalEspIdfPinIsValid(pCfg->pinRx))
    {
        return false;
    }

    espIdfUart_t *pHw = (espIdfUart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->port      = port;
    pHw->pDev      = UART_LL_GET_HW(port);
    pHw->lock      = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;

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

    if (esp_intr_alloc(
            uart_periph_signal[port].irq, s_intrFlags(pCfg->irqPrio), s_uartIsr,
            pObj, &pHw->intr
        ) != ESP_OK)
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
        uint32_t avail = uart_ll_get_rxfifo_len(pHw->pDev);
        while (avail > 0U)
        {
            uint8_t byte = 0U;
            uart_ll_read_rxfifo(pHw->pDev, &byte, 1U);
            if (pHw->rxByteCb != NULL)
            {
                pHw->rxByteCb(pHw->pCbCtx, byte);
            }
            --avail;
        }
        uart_ll_clr_intsts_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    }

    if ((status & (uint32_t)UART_INTR_TXFIFO_EMPTY) != 0U)
    {
        uart_ll_clr_intsts_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
        portENTER_CRITICAL_SAFE(&pHw->lock);
        const bool bTxEnabled = pHw->bTxIrq;
        if (!bTxEnabled || pHw->txEmptyCb == NULL)
        {
            pHw->bTxIrq = false;
            uart_ll_disable_intr_mask(
                pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY
            );
        }
        portEXIT_CRITICAL_SAFE(&pHw->lock);
        if (bTxEnabled && pHw->txEmptyCb != NULL)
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

static int
s_intrFlags
(
    uint32_t irqPrio
)
{
    if (irqPrio <= 5U)
    {
        return ESP_INTR_FLAG_LEVEL3;
    }
    if (irqPrio <= 10U)
    {
        return ESP_INTR_FLAG_LEVEL2;
    }
    return ESP_INTR_FLAG_LEVEL1;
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
    portENTER_CRITICAL_SAFE(&pHw->lock);
    pHw->bRxIrq = true;
    uart_ll_clr_intsts_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    uart_ll_ena_intr_mask(pHw->pDev, ESPIDF_UART_RX_INTR_MASK);
    portEXIT_CRITICAL_SAFE(&pHw->lock);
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
    portENTER_CRITICAL_SAFE(&pHw->lock);
    pHw->bTxIrq = bEnable;
    if (bEnable)
    {
        uart_ll_ena_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
    }
    else
    {
        uart_ll_disable_intr_mask(pHw->pDev, (uint32_t)UART_INTR_TXFIFO_EMPTY);
    }
    portEXIT_CRITICAL_SAFE(&pHw->lock);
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
    if (pHw == NULL || pHw->pDev == NULL || pData == NULL || len == 0U)
    {
        return false;
    }

    const int64_t start = esp_timer_get_time();
    uint32_t      sent  = 0U;
    while (sent < (uint32_t)len)
    {
        uint32_t room = uart_ll_get_txfifo_len(pHw->pDev);
        if (room == 0U)
        {
            if (timeoutMs != UINT32_MAX &&
                (esp_timer_get_time() - start) > ((int64_t)timeoutMs * 1000LL))
            {
                return false;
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
    return true;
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
