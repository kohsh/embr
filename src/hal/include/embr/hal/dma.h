/**
 * @file dma.h
 * @brief Buffers that a DMA may write to, on every chip.
 *
 * Some chips have a cache in front of their RAM (the ESP32-P4). What a DMA writes there
 * is seen only once the cache has dropped its lines, and everything else in those lines
 * goes with it. So a buffer that a DMA receives into begins at a line and is whole lines
 * long. Sending has no such limit.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdint.h>

/* ==== Defines ============================================================= */

/** @brief The longest cache line of all chips, in bytes. @since hal 3.0.0 */
#define EMBR_HAL_DMA_ALIGN (64U)

/** @brief @p len rounded up to whole lines. @since hal 3.0.0 */
#define EMBR_HAL_DMA_LEN(len)                                                  \
    ((((len) + EMBR_HAL_DMA_ALIGN) - 1U) & ~(EMBR_HAL_DMA_ALIGN - 1U))

/**
 * @brief Declares the array @p name of at least @p len bytes that a DMA may write to:
 *        `static EMBR_HAL_DMA_BUFFER(s_rx, 100U);`
 * @since hal 3.0.0
 */
#define EMBR_HAL_DMA_BUFFER(name, len)                                         \
    alignas(64) uint8_t name[EMBR_HAL_DMA_LEN(len)]

/** @} */ /* end of embr_hal */
