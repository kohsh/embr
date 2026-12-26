/**
 * @file stm32_spi_family.h
 * @brief STM32G4 SPI port table (DMAMUX TX and RX requests) and DMA memory
 *        increment helper for `stm32_common/stm32_spi.c`.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* ==== Constants =========================================================== */

/* clang-format off */
/** @brief STM32G4 SPIs: id, regs, RCC reg, RCC mask, APB2, IRQ, TX DMAMUX req, RX DMAMUX req (RM0440 Table 91). */
#define EMBR_HAL_STM32_SPI_PORTS                                                                                            \
    {EMBR_HAL_SPI_1, SPI1, &RCC->APB2ENR,  RCC_APB2ENR_SPI1EN,  true,  SPI1_IRQn, DMA_REQUEST_SPI1_TX, DMA_REQUEST_SPI1_RX}, \
    {EMBR_HAL_SPI_2, SPI2, &RCC->APB1ENR1, RCC_APB1ENR1_SPI2EN, false, SPI2_IRQn, DMA_REQUEST_SPI2_TX, DMA_REQUEST_SPI2_RX}, \
    {EMBR_HAL_SPI_3, SPI3, &RCC->APB1ENR1, RCC_APB1ENR1_SPI3EN, false, SPI3_IRQn, DMA_REQUEST_SPI3_TX, DMA_REQUEST_SPI3_RX},
/* clang-format on */

/* ==== Inline Functions ==================================================== */

/** @brief Configures memory address increment on a stopped G4 DMA channel. */
static inline void
embrHalStm32DmaSetMemInc(
    DMA_HandleTypeDef *pDma,
    bool               bEnable
)
{
    if (bEnable)
    {
        pDma->Init.MemInc = DMA_MINC_ENABLE;
        SET_BIT(pDma->Instance->CCR, DMA_CCR_MINC);
    }
    else
    {
        pDma->Init.MemInc = DMA_MINC_DISABLE;
        CLEAR_BIT(pDma->Instance->CCR, DMA_CCR_MINC);
    }
}
