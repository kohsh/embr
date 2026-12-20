/**
 * @file hal.h
 * @ingroup embr_boot_port_espidf
 * @brief Embr Boot's platform (#embrBootHal_t) on ESP-IDF SPI flash.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/port/espidf/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Draws the bootloader's status (NULL for a board without a screen).
 * @since boot_port_espidf 1.0.0
 */
typedef void (*embrBootEspidfDisplayFn_t)(
    void                 *pCtx,
    const embrBootView_t *pView
);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The platform for @p pBsp (kept; one board per image).
 * @since boot_port_espidf 1.0.0
 */
const embrBootHal_t *
embrBootPortHal(const embrBootBsp_t *pBsp, embrBootEspidfDisplayFn_t display);

/**
 * @brief Programs @p len bytes at flash offset @p address, only inside the
 *        layout's state sector or slot (4-byte aligned).
 * @since boot_port_espidf 1.0.0
 */
bool embrBootPortFlashProgram(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Erases the layout's sector with controller number @p sectorIndex
 *        (the state sector or a slot sector), blocking.
 * @since boot_port_espidf 1.0.0
 */
bool embrBootPortFlashEraseStart(
    const embrBootLayout_t *pLayout,
    uint32_t                sectorIndex
);

#ifdef __cplusplus
}
#endif
