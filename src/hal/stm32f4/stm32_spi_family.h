/**
 * @file stm32_spi_family.h
 * @brief STM32F4 SPI port table (TX and RX DMA channels) and DMA memory
 *        increment helper for `stm32_common/stm32_spi.c`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Constants =========================================================== */

/* clang-format off */
/** @brief STM32F4 SPIs: id, regs, RCC reg, RCC mask, APB2, IRQ, TX DMA ch, RX DMA ch (RM0383 Table 28-29). */
#define EMBR_HAL_STM32_SPI_PORTS                                                                                    \
    {EMBR_HAL_SPI_1, SPI1, &RCC->APB2ENR, RCC_APB2ENR_SPI1EN, true,  SPI1_IRQn, DMA_CHANNEL_3, DMA_CHANNEL_3},      \
    {EMBR_HAL_SPI_2, SPI2, &RCC->APB1ENR, RCC_APB1ENR_SPI2EN, false, SPI2_IRQn, DMA_CHANNEL_0, DMA_CHANNEL_0},      \
    {EMBR_HAL_SPI_3, SPI3, &RCC->APB1ENR, RCC_APB1ENR_SPI3EN, false, SPI3_IRQn, DMA_CHANNEL_0, DMA_CHANNEL_0},
/* clang-format on */

/* ==== Inline Functions ==================================================== */

/** @brief Configures memory address increment on a stopped F4 DMA stream. */
static inline void
embrHalStm32DmaSetMemInc(
    DMA_HandleTypeDef *pDma,
    bool               bEnable
)
{
    if (bEnable)
    {
        pDma->Init.MemInc = DMA_MINC_ENABLE;
        SET_BIT(pDma->Instance->CR, DMA_SxCR_MINC);
    }
    else
    {
        pDma->Init.MemInc = DMA_MINC_DISABLE;
        CLEAR_BIT(pDma->Instance->CR, DMA_SxCR_MINC);
    }
}
