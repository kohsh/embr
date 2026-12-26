/**
 * @file stm32_dma.c
 * @brief The STM32G4's DMA: two controllers of eight channels, any request on any of them.
 */

/* ==== Application Includes ================================================ */
#include "stm32_dma.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define CONTROLLER_COUNT (2U)
#define STREAM_COUNT     (8U)

static DMA_Channel_TypeDef *const kStreams[CONTROLLER_COUNT][STREAM_COUNT] = {
    {DMA1_Channel1, DMA1_Channel2, DMA1_Channel3, DMA1_Channel4, DMA1_Channel5,
     DMA1_Channel6, DMA1_Channel7, DMA1_Channel8},
    {DMA2_Channel1, DMA2_Channel2, DMA2_Channel3, DMA2_Channel4, DMA2_Channel5,
     DMA2_Channel6, DMA2_Channel7, DMA2_Channel8},
};

static const IRQn_Type kIrqs[CONTROLLER_COUNT][STREAM_COUNT] = {
    {DMA1_Channel1_IRQn, DMA1_Channel2_IRQn, DMA1_Channel3_IRQn,
     DMA1_Channel4_IRQn, DMA1_Channel5_IRQn, DMA1_Channel6_IRQn,
     DMA1_Channel7_IRQn, DMA1_Channel8_IRQn},
    {DMA2_Channel1_IRQn, DMA2_Channel2_IRQn, DMA2_Channel3_IRQn,
     DMA2_Channel4_IRQn, DMA2_Channel5_IRQn, DMA2_Channel6_IRQn,
     DMA2_Channel7_IRQn, DMA2_Channel8_IRQn},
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
    __HAL_RCC_DMAMUX1_CLK_ENABLE();

    const uint32_t controller         = pDma->controller - 1U;
    pHandle->Instance                 = kStreams[controller][pDma->stream];
    pHandle->Init.Request             = request;
    pHandle->Init.Direction           = direction;
    pHandle->Init.PeriphInc           = DMA_PINC_DISABLE;
    pHandle->Init.MemInc              = DMA_MINC_ENABLE;
    pHandle->Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    pHandle->Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    pHandle->Init.Mode                = DMA_NORMAL;
    pHandle->Init.Priority            = DMA_PRIORITY_MEDIUM;
    if (HAL_DMA_Init(pHandle) != HAL_OK)
    {
        return false;
    }
    const IRQn_Type irqn = kIrqs[controller][pDma->stream];
    HAL_NVIC_SetPriority(irqn, irqPrio, 0U);
    HAL_NVIC_EnableIRQ(irqn);
    return true;
}
