/**
 * @file dma.h
 * @ingroup embr_hal_stm32
 * @brief Which DMA streams a peripheral uses, for the `pBackend` of its config.
 *
 * @addtogroup embr_hal_stm32
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief One DMA stream (STM32F4) or channel (STM32G4). The program's vector
 *        table calls the peripheral's DMA handler from this stream's interrupt.
 * @since hal_stm32f4 3.0.0
 */
typedef struct embrHalStm32Dma
{
    /** 1 for DMA1, 2 for DMA2; 0 for no DMA. */
    uint8_t controller;
    /**
     * Counted from 0. On STM32F4 it must be one that serves the peripheral
     * (the reference manual's request table). On STM32G4 any does, and 0 is
     * what the manual calls channel 1.
     */
    uint8_t stream;
} embrHalStm32Dma_t;

/** @brief `pBackend` of an SPI config with `bDma`. @since hal_stm32f4 3.0.0 */
typedef struct embrHalStm32SpiDma
{
    embrHalStm32Dma_t tx;
    /** RX DMA stream/channel (leave zeroed for TX-only DMA). @since hal_stm32f4 3.0.0 */
    embrHalStm32Dma_t rx;
} embrHalStm32SpiDma_t;

/** @brief `pBackend` of a UART config that uses DMA. @since hal_stm32f4 3.0.0 */
typedef struct embrHalStm32UartDma
{
    embrHalStm32Dma_t tx;
    embrHalStm32Dma_t rx;
} embrHalStm32UartDma_t;

/** @brief `pBackend` of an ADC config that uses DMA. @since hal_stm32f4 3.0.0 */
typedef struct embrHalStm32AdcDma
{
    embrHalStm32Dma_t rx;
} embrHalStm32AdcDma_t;

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal_stm32 */
