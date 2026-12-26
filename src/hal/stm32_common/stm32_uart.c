/**
 * @file stm32_uart.c
 * @brief STM32 USART HAL implementation (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_pin.h"

#include <embr/hal/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Uart
{
    UART_HandleTypeDef     huart;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
} stm32Uart_t;

/** @brief One of the chip's UARTs, and what it hangs on. */
typedef struct stm32UartPort
{
    embrHalUartId_t    id;
    USART_TypeDef     *pInstance;
    volatile uint32_t *pClockEnable; /**< The RCC register that turns it on. */
    uint32_t           clockMask;    /**< Its bit there. */
    IRQn_Type          irqn;
} stm32UartPort_t;

_Static_assert(
    sizeof(stm32Uart_t) <= EMBR_HAL_UART_STORAGE_SIZE,
    "EMBR_HAL_UART_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Uart_t) <= 8U,
    "stm32Uart_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalUartObj_t, storage) % 8U) == 0U,
    "embrHalUartObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static const stm32UartPort_t *s_findUart(embrHalUartId_t id);
static void s_uartSetItMasked(stm32Uart_t *pHw, uint32_t it, bool bEnable);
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

static const stm32UartPort_t kUarts[] = {EMBR_HAL_STM32_UARTS};

static const embrHalUartOps_t stm32UartOps = {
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

    const stm32UartPort_t *pPort = s_findUart(pCfg->uart);
    if (pPort == NULL)
    {
        return false;
    }

    stm32Uart_t *pHw = (stm32Uart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;

    SET_BIT(*pPort->pClockEnable, pPort->clockMask);
    (void)READ_BIT(*pPort->pClockEnable, pPort->clockMask);
    // Pulled up, so that an open line reads as idle.
    if (!embrHalStm32PinRoute(
            pCfg->pinTx, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ) ||
        !embrHalStm32PinRoute(
            pCfg->pinRx, EMBR_HAL_GPIO_PULL_UP, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }

    HAL_NVIC_SetPriority(pPort->irqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pPort->irqn);

    pHw->huart.Instance          = pPort->pInstance;
    pHw->huart.Init.BaudRate     = pCfg->baudrate;
    pHw->huart.Init.WordLength   = UART_WORDLENGTH_8B;
    pHw->huart.Init.StopBits     = UART_STOPBITS_1;
    pHw->huart.Init.Parity       = UART_PARITY_NONE;
    pHw->huart.Init.Mode         = UART_MODE_TX_RX;
    pHw->huart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    pHw->huart.Init.OverSampling = UART_OVERSAMPLING_16;

    if (HAL_UART_Init(&pHw->huart) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32UartOps;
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
    stm32Uart_t *pHw = (stm32Uart_t *)pObj->iface.pCtx;
    if (pHw->huart.Instance == NULL)
    {
        return;
    }

    USART_TypeDef *pUart  = pHw->huart.Instance;
    const uint32_t status = embrHalStm32UartStatus(pUart);
    const uint32_t cr1    = pUart->CR1;

    if ((status &
         (EMBR_HAL_STM32_UART_RX_READY | EMBR_HAL_STM32_UART_ERRORS)) != 0U)
    {
        const uint8_t byte = embrHalStm32UartTake(pUart);
        if ((status & EMBR_HAL_STM32_UART_RX_READY) != 0U &&
            pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }

    if (((status & EMBR_HAL_STM32_UART_TX_READY) != 0U) &&
        ((cr1 & USART_CR1_TXEIE) != 0U))
    {
        if (pHw->txEmptyCb != NULL)
        {
            pHw->txEmptyCb(pHw->pCbCtx);
        }
        else
        {
            s_uartSetItMasked(pHw, UART_IT_TXE, false);
        }
    }
}

/* ==== Static Function Implementations ===================================== */

static const stm32UartPort_t *
s_findUart
(
    embrHalUartId_t id
)
{
    for (size_t i = 0U; i < (sizeof kUarts / sizeof kUarts[0]); ++i)
    {
        if (kUarts[i].id == id)
        {
            return &kUarts[i];
        }
    }
    return NULL;
}

static void
s_uartSetItMasked
(
    stm32Uart_t *pHw,
    uint32_t     it,
    bool         bEnable
)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (bEnable)
    {
        __HAL_UART_ENABLE_IT(&pHw->huart, it);
    }
    else
    {
        __HAL_UART_DISABLE_IT(&pHw->huart, it);
    }
    __set_PRIMASK(primask);
}

static bool
s_uartEnableRxIrq
(
    void *pCtx
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL)
    {
        return false;
    }
    s_uartSetItMasked(pHw, UART_IT_RXNE, true);
    return true;
}

static void
s_uartSetTxIrq
(
    void *pCtx,
    bool  bEnable
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL)
    {
        return;
    }
    s_uartSetItMasked(pHw, UART_IT_TXE, bEnable);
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
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw == NULL || pHw->huart.Instance == NULL || pData == NULL ||
        len == 0U)
    {
        return false;
    }
    return HAL_UART_Transmit(
               &pHw->huart, (uint8_t *)(uintptr_t)pData, len, timeoutMs
           ) == HAL_OK;
}

static void
s_uartWriteByteIsr
(
    void   *pCtx,
    uint8_t byte
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw != NULL && pHw->huart.Instance != NULL)
    {
        embrHalStm32UartPut(pHw->huart.Instance, byte);
    }
}
