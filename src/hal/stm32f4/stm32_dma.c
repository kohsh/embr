/**
 * @file stm32_dma.c
 * @brief The STM32F4's DMA: two controllers of eight streams.
 */

/* ==== Application Includes ================================================ */
#include "stm32_dma.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define CONTROLLER_COUNT (2U)
#define STREAM_COUNT     (8U)

static DMA_Stream_TypeDef *const kStreams[CONTROLLER_COUNT][STREAM_COUNT] = {
    {DMA1_Stream0, DMA1_Stream1, DMA1_Stream2, DMA1_Stream3, DMA1_Stream4,
     DMA1_Stream5, DMA1_Stream6, DMA1_Stream7},
    {DMA2_Stream0, DMA2_Stream1, DMA2_Stream2, DMA2_Stream3, DMA2_Stream4,
     DMA2_Stream5, DMA2_Stream6, DMA2_Stream7},
};

static const IRQn_Type kIrqs[CONTROLLER_COUNT][STREAM_COUNT] = {
    {DMA1_Stream0_IRQn, DMA1_Stream1_IRQn, DMA1_Stream2_IRQn, DMA1_Stream3_IRQn,
     DMA1_Stream4_IRQn, DMA1_Stream5_IRQn, DMA1_Stream6_IRQn,
     DMA1_Stream7_IRQn},
    {DMA2_Stream0_IRQn, DMA2_Stream1_IRQn, DMA2_Stream2_IRQn, DMA2_Stream3_IRQn,
     DMA2_Stream4_IRQn, DMA2_Stream5_IRQn, DMA2_Stream6_IRQn,
     DMA2_Stream7_IRQn},
};

/* ==== Function Implementations ============================================ */

bool
embrHalStm32DmaOpen
(
    DMA_HandleTypeDef       *pHandle,
    const embrHalStm32Dma_t *pDma,
    uint32_t                 request,
    uint32_t                 direction,
    uint32_t                 irqPrio
)
{
    if (pDma->controller == 0U || pDma->controller > CONTROLLER_COUNT ||
        pDma->stream >= STREAM_COUNT)
    {
        return false;
    }
    if (pDma->controller == 1U)
    {
        __HAL_RCC_DMA1_CLK_ENABLE();
    }
    else
    {
        __HAL_RCC_DMA2_CLK_ENABLE();
    }

    const uint32_t controller         = pDma->controller - 1U;
    pHandle->Instance                 = kStreams[controller][pDma->stream];
    pHandle->Init.Channel             = request;
    pHandle->Init.Direction           = direction;
    pHandle->Init.PeriphInc           = DMA_PINC_DISABLE;
    pHandle->Init.MemInc              = DMA_MINC_ENABLE;
    pHandle->Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    pHandle->Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    pHandle->Init.Mode                = DMA_NORMAL;
    pHandle->Init.Priority            = DMA_PRIORITY_MEDIUM;
    pHandle->Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(pHandle) != HAL_OK)
    {
        return false;
    }
    const IRQn_Type irqn = kIrqs[controller][pDma->stream];
    HAL_NVIC_SetPriority(irqn, irqPrio, 0U);
    HAL_NVIC_EnableIRQ(irqn);
    return true;
}
