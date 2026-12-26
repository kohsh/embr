/**
 * @file stm32_dma.h
 * @brief Opening a DMA stream. The STM32F4 has streams with fixed requests, the
 *        STM32G4 channels behind a multiplexer: each family has its own
 *        `stm32_dma.c`.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/stm32/dma.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Function Prototypes ================================================= */

/**
 * @brief Sets @p pHandle up to move bytes between memory and a peripheral, and
 *        turns the stream's interrupt on.
 * @param pHandle   ST's handle; the caller links it to the peripheral's.
 * @param pDma      The stream.
 * @param request   What starts each byte: `DMA_CHANNEL_*` on STM32F4,
 *                  `DMA_REQUEST_*` on STM32G4.
 * @param direction `DMA_MEMORY_TO_PERIPH` or `DMA_PERIPH_TO_MEMORY`.
 * @param irqPrio   The stream's interrupt priority, 0 to 15.
 * @return False if there is no such stream.
 */
bool embrHalStm32DmaOpen(
    DMA_HandleTypeDef       *pHandle,
    const embrHalStm32Dma_t *pDma,
    uint32_t                 request,
    uint32_t                 direction,
    uint32_t                 irqPrio
);
