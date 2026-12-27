/**
 * @file stm32_uart.c
 * @brief STM32 USART HAL implementation with byte-mode IRQs and DMA TX /
 *        circular-DMA + IDLE RX (opaque handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/uart_engine.h"
#include "stm32_dma.h"
#include "stm32_pin.h"
#include "stm32_uart_dma.h"

#include <embr/hal/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Uart
{
    embrHalUartEngine_t
        engine; /**< First: the engine\'s context is this struct. */
    UART_HandleTypeDef     huart;
    DMA_HandleTypeDef      hdmaTx;
    DMA_HandleTypeDef      hdmaRx;
    embrHalUartRxByteFn_t  rxByteCb;
    embrHalUartTxEmptyFn_t txEmptyCb;
    void                  *pCbCtx;
    uint16_t               rxRingBytes;
    uint16_t rxAt; /**< Where the DMA was in the ring when asked last. */
    /** From the interrupts to the engine's questions. */
    bool bTxDone;
    bool bTxFailed;
    bool bRxLost;
    bool bHasDmaTx;
    bool bHasDmaRx;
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
static void     s_uartSetItMasked(stm32Uart_t *pHw, uint32_t it, bool bEnable);
static void     s_dmaTxCpltCb(DMA_HandleTypeDef *pHdma);
static void     s_dmaTxErrCb(DMA_HandleTypeDef *pHdma);
static void     s_dmaRxErrCb(DMA_HandleTypeDef *pHdma);
static void     s_dmaRxCb(DMA_HandleTypeDef *pHdma);
static bool     s_txStart(void *pCtx, const uint8_t *pData, uint16_t len);
static bool     s_txIsOver(void *pCtx, embrHalStatus_t *pStatus);
static void     s_txStop(void *pCtx);
static bool     s_rxStart(void *pCtx, uint8_t *pRing, uint16_t ringBytes);
static uint32_t s_rxTake(void *pCtx, bool bAll, bool *pbLost);
static void     s_rxStop(void *pCtx);
static embrHalStatus_t
s_uartStartTransmit(void *pCtx, const uint8_t *pData, uint16_t len);
static embrHalStatus_t
s_uartStartReceive(void *pCtx, uint8_t *pRing, uint16_t ringBytes);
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

static const embrHalUartPort_t kPort = {
    .pIrq     = &embrHalChipIrqPort,
    .txStart  = s_txStart,
    .txIsOver = s_txIsOver,
    .txStop   = s_txStop,
    .rxStart  = s_rxStart,
    .rxTake   = s_rxTake,
    .rxStop   = s_rxStop,
};

static const embrHalUartOps_t stm32UartOps = {
    .enableRxIrq      = s_uartEnableRxIrq,
    .setTxIrq         = s_uartSetTxIrq,
    .transmitBlocking = s_uartTransmitBlocking,
    .writeByteIsr     = s_uartWriteByteIsr,
    .startTransmit    = s_uartStartTransmit,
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
    embrHalUartEngineInit(&pHw->engine, &kPort, pCfg);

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

    if (pCfg->pBackend != NULL)
    {
        const embrHalStm32UartDma_t *pDma =
            (const embrHalStm32UartDma_t *)pCfg->pBackend;
        uint32_t txReq = 0U;
        uint32_t rxReq = 0U;
        if (!embrHalStm32UartDmaRequests(pCfg->uart, &txReq, &rxReq))
        {
            return false;
        }
        if (pDma->tx.controller != 0U)
        {
            if (!embrHalStm32DmaOpen(
                    &pHw->hdmaTx, &pDma->tx, txReq, DMA_MEMORY_TO_PERIPH,
                    pCfg->irqPrio
                ))
            {
                return false;
            }
            pHw->hdmaTx.Parent            = pHw;
            pHw->hdmaTx.XferCpltCallback  = s_dmaTxCpltCb;
            pHw->hdmaTx.XferErrorCallback = s_dmaTxErrCb;
            pHw->bHasDmaTx                = true;
        }
        if (pDma->rx.controller != 0U)
        {
            if (!embrHalStm32DmaOpen(
                    &pHw->hdmaRx, &pDma->rx, rxReq, DMA_PERIPH_TO_MEMORY,
                    pCfg->irqPrio
                ))
            {
                return false;
            }
            pHw->hdmaRx.Init.Mode = DMA_CIRCULAR;
            if (HAL_DMA_Init(&pHw->hdmaRx) != HAL_OK)
            {
                return false;
            }
            pHw->hdmaRx.Parent = pHw;
            pHw->hdmaRx.XferHalfCpltCallback =
                s_dmaRxCb;                             // Else ST's HAL leaves
            pHw->hdmaRx.XferCpltCallback  = s_dmaRxCb; // their interrupts off
            pHw->hdmaRx.XferErrorCallback = s_dmaRxErrCb;
            pHw->bHasDmaRx                = true;
        }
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

    if (embrHalUartEngineIsReceiving(&pHw->engine))
    {
        // The DMA takes the bytes. This is the end of a burst, or a byte that got lost.
        const bool bPause = embrHalStm32UartIsIdle(status);
        if (bPause || (status & EMBR_HAL_STM32_UART_ERRORS) != 0U)
        {
            pHw->bRxLost = pHw->bRxLost || embrHalStm32UartIsOverrun(status);
            embrHalStm32UartClearIdleAndErrors(pUart);
            embrHalUartEngineRxInterrupt(&pHw->engine, bPause);
        }
    }
    else if ((status & (EMBR_HAL_STM32_UART_RX_READY |
                        EMBR_HAL_STM32_UART_ERRORS)) != 0U)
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

void
embrHalUartDmaTxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Uart_t *pHw = (stm32Uart_t *)pObj->iface.pCtx;
    if (pHw->bHasDmaTx)
    {
        HAL_DMA_IRQHandler(
            &pHw->hdmaTx
        ); // Calls s_dmaTxCpltCb() or s_dmaTxErrCb()
        embrHalUartEngineTxInterrupt(&pHw->engine);
    }
}

void
embrHalUartDmaRxIrqHandler
(
    embrHalUartObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32Uart_t *pHw = (stm32Uart_t *)pObj->iface.pCtx;
    if (pHw->bHasDmaRx)
    {
        HAL_DMA_IRQHandler(&pHw->hdmaRx);
        embrHalUartEngineRxInterrupt(&pHw->engine, false);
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
    const uint32_t state = embrHalChipLock();
    if (bEnable)
    {
        __HAL_UART_ENABLE_IT(&pHw->huart, it);
    }
    else
    {
        __HAL_UART_DISABLE_IT(&pHw->huart, it);
    }
    embrHalChipUnlock(state);
}

static void
s_dmaTxCpltCb
(
    DMA_HandleTypeDef *pHdma
)
{
    ((stm32Uart_t *)pHdma->Parent)->bTxDone = true;
}

static void
s_dmaTxErrCb
(
    DMA_HandleTypeDef *pHdma
)
{
    ((stm32Uart_t *)pHdma->Parent)->bTxFailed = true;
}

static void
s_dmaRxErrCb
(
    DMA_HandleTypeDef *pHdma
)
{
    ((stm32Uart_t *)pHdma->Parent)->bRxLost = true;
}

/** @brief Half of the ring, or all: embrHalUartDmaRxIrqHandler() goes on from there. */
static void
s_dmaRxCb
(
    DMA_HandleTypeDef *pHdma
)
{
    (void)pHdma;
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
        len == 0U || !embrHalUartEngineBeginTransmit(&pHw->engine))
    {
        return false;
    }
    const bool bOk =
        HAL_UART_Transmit(
            &pHw->huart, (uint8_t *)(uintptr_t)pData, len, timeoutMs
        ) == HAL_OK;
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
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw != NULL && pHw->huart.Instance != NULL)
    {
        embrHalStm32UartPut(pHw->huart.Instance, byte);
    }
}

/** @brief Without a DMA stream in the config there is nothing to send with. */
static embrHalStatus_t
s_uartStartTransmit
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    return ((const stm32Uart_t *)pCtx)->bHasDmaTx
               ? embrHalUartEngineStartTransmit(pCtx, pData, len)
               : EMBR_HAL_UNSUPPORTED;
}

static embrHalStatus_t
s_uartStartReceive
(
    void    *pCtx,
    uint8_t *pRing,
    uint16_t ringBytes
)
{
    return ((const stm32Uart_t *)pCtx)->bHasDmaRx
               ? embrHalUartEngineStartReceive(pCtx, pRing, ringBytes)
               : EMBR_HAL_UNSUPPORTED;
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
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (!pHw->bHasDmaTx)
    {
        return false;
    }
    USART_TypeDef *pUart = pHw->huart.Instance;
    pHw->bTxDone         = false;
    pHw->bTxFailed       = false;
    if (HAL_DMA_Start_IT(
            &pHw->hdmaTx, (uint32_t)(uintptr_t)pData,
            embrHalStm32UartTxDrAddr(pUart), len
        ) != HAL_OK)
    {
        return false;
    }
    SET_BIT(pUart->CR3, USART_CR3_DMAT);
    return true;
}

static bool
s_txIsOver
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (!pHw->bTxDone && !pHw->bTxFailed)
    {
        return false;
    }
    *pStatus = pHw->bTxFailed ? EMBR_HAL_ERROR : EMBR_HAL_OK;
    CLEAR_BIT(pHw->huart.Instance->CR3, USART_CR3_DMAT);
    pHw->bTxDone   = false;
    pHw->bTxFailed = false;
    return true;
}

static void
s_txStop
(
    void *pCtx
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw->bHasDmaTx)
    {
        CLEAR_BIT(pHw->huart.Instance->CR3, USART_CR3_DMAT);
        (void)HAL_DMA_Abort(&pHw->hdmaTx);
    }
    pHw->bTxDone   = false;
    pHw->bTxFailed = false;
}

static bool
s_rxStart
(
    void    *pCtx,
    uint8_t *pRing,
    uint16_t ringBytes
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (!pHw->bHasDmaRx)
    {
        return false;
    }
    USART_TypeDef *pUart = pHw->huart.Instance;
    pHw->rxRingBytes     = ringBytes;
    pHw->rxAt            = 0U;
    pHw->bRxLost         = false;
    CLEAR_BIT(pUart->CR1, USART_CR1_RXNEIE);
    embrHalStm32UartClearIdleAndErrors(pUart);
    if (HAL_DMA_Start_IT(
            &pHw->hdmaRx, embrHalStm32UartRxDrAddr(pUart),
            (uint32_t)(uintptr_t)pRing, ringBytes
        ) != HAL_OK)
    {
        return false;
    }
    SET_BIT(pUart->CR3, USART_CR3_DMAR | USART_CR3_EIE);
    SET_BIT(pUart->CR1, USART_CR1_IDLEIE);
    return true;
}

/**
 * @brief How far the DMA has got. It interrupts at half of the ring and at its end, so
 *        that it never gets around between two questions.
 */
static uint32_t
s_rxTake
(
    void *pCtx,
    bool  bAll,
    bool *pbLost
)
{
    (void)bAll; // The bytes are in the ring already
    stm32Uart_t   *pHw  = (stm32Uart_t *)pCtx;
    const uint32_t size = pHw->rxRingBytes;
    const uint32_t at   = (size - __HAL_DMA_GET_COUNTER(&pHw->hdmaRx)) % size;
    const uint32_t come = ((at + size) - pHw->rxAt) % size;
    pHw->rxAt           = (uint16_t)at;
    *pbLost             = pHw->bRxLost;
    pHw->bRxLost        = false;
    return come;
}

static void
s_rxStop
(
    void *pCtx
)
{
    stm32Uart_t *pHw = (stm32Uart_t *)pCtx;
    if (pHw->bHasDmaRx)
    {
        CLEAR_BIT(pHw->huart.Instance->CR1, USART_CR1_IDLEIE);
        CLEAR_BIT(pHw->huart.Instance->CR3, USART_CR3_DMAR | USART_CR3_EIE);
        (void)HAL_DMA_Abort(&pHw->hdmaRx);
        embrHalStm32UartClearIdleAndErrors(pHw->huart.Instance);
    }
}
