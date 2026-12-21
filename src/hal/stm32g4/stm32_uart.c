/**
 * @file stm32_uart.c
 * @brief STM32G4 USART HAL implementation (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/uart.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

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

static USART_TypeDef *s_mapUart(embrHalUartId_t id);
static void           s_enableUartClk(embrHalUartId_t id);
static IRQn_Type      s_mapUartIrqn(embrHalUartId_t id);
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

    USART_TypeDef *pUartInst = s_mapUart(pCfg->uart);
    if (pUartInst == NULL)
    {
        return false;
    }

    stm32Uart_t *pHw = (stm32Uart_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->rxByteCb  = pCfg->rxByteCb;
    pHw->txEmptyCb = pCfg->txEmptyCb;
    pHw->pCbCtx    = pCfg->pCbCtx;

    s_enableUartClk(pCfg->uart);
    if (!embrHalGpioConfigureAf(&pCfg->pinTx) ||
        !embrHalGpioConfigureAf(&pCfg->pinRx))
    {
        return false;
    }

    IRQn_Type irqn = s_mapUartIrqn(pCfg->uart);
    HAL_NVIC_SetPriority(irqn, pCfg->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(irqn);

    pHw->huart.Instance                    = pUartInst;
    pHw->huart.Init.BaudRate               = pCfg->baudrate;
    pHw->huart.Init.WordLength             = UART_WORDLENGTH_8B;
    pHw->huart.Init.StopBits               = UART_STOPBITS_1;
    pHw->huart.Init.Parity                 = UART_PARITY_NONE;
    pHw->huart.Init.Mode                   = UART_MODE_TX_RX;
    pHw->huart.Init.HwFlowCtl              = UART_HWCONTROL_NONE;
    pHw->huart.Init.OverSampling           = UART_OVERSAMPLING_16;
    pHw->huart.Init.OneBitSampling         = UART_ONE_BIT_SAMPLE_DISABLE;
    pHw->huart.Init.ClockPrescaler         = UART_PRESCALER_DIV1;
    pHw->huart.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

    if (HAL_UART_Init(&pHw->huart) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32UartOps;
    pObj->iface.pCtx = pHw;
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

    USART_TypeDef *pUart = pHw->huart.Instance;
    const uint32_t isr   = pUart->ISR;
    const uint32_t cr1   = pUart->CR1;

    if ((isr & (USART_ISR_RXNE_RXFNE | USART_ISR_ORE | USART_ISR_FE |
                USART_ISR_NE | USART_ISR_PE)) != 0U)
    {
        const uint8_t byte = (uint8_t)(pUart->RDR & 0xFFU);
        pUart->ICR =
            USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
        if ((isr & USART_ISR_RXNE_RXFNE) != 0U && pHw->rxByteCb != NULL)
        {
            pHw->rxByteCb(pHw->pCbCtx, byte);
        }
    }

    if (((isr & USART_ISR_TXE_TXFNF) != 0U) && ((cr1 & USART_CR1_TXEIE) != 0U))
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

static USART_TypeDef *
s_mapUart
(
    embrHalUartId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_UART_1: return USART1;
        case EMBR_HAL_UART_2: return USART2;
        default: return NULL;
    }
}

static void
s_enableUartClk
(
    embrHalUartId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_UART_1: __HAL_RCC_USART1_CLK_ENABLE(); break;
        case EMBR_HAL_UART_2: __HAL_RCC_USART2_CLK_ENABLE(); break;
        default: break;
    }
}

static IRQn_Type
s_mapUartIrqn
(
    embrHalUartId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_UART_1: return USART1_IRQn;
        case EMBR_HAL_UART_2: return USART2_IRQn;
        default: return USART1_IRQn;
    }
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
        pHw->huart.Instance->TDR = byte;
    }
}
