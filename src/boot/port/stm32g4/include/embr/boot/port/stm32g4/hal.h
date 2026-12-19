/**
 * @file hal.h
 * @ingroup embr_boot_port_stm32g4
 * @brief Embr Boot's platform (#embrBootHal_t) on the STM32G4 lite HAL: flash
 *        limited to the board's app slot (8-byte double-word program, 2 KB
 *        page erase), the CRC unit, the 1 ms tick, the watchdog, the update
 *        button, USB CDC and the option bytes.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/port/stm32g4/bsp.h>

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
 * @brief A status screen: shows @p pView (see #embrBootHal_t::display).
 * @since boot_port_stm32g4 1.0.0
 */
typedef void (*embrBootG4DisplayFn_t)(void *pCtx, const embrBootView_t *pView);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The platform for @p pBsp's board, its screen drawn by @p display
 *        (NULL for none). One board per program: the table and @p pBsp are
 *        kept for the program's life.
 * @since boot_port_stm32g4 1.0.0
 */
const embrBootHal_t *
embrBootPortHal(const embrBootBsp_t *pBsp, embrBootG4DisplayFn_t display);

/**
 * @brief Programs @p len bytes (an 8-byte multiple, 8-byte aligned) inside
 *        the app slot; false outside it, unaligned, or on a flash error.
 * @since boot_port_stm32g4 1.0.0
 */
bool embrBootPortFlashProgram(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Starts erasing the 2 KB slot page the flash controller numbers
 *        @p pageNumber (`0..255`); false if it isn't one of the slot's.
 * @since boot_port_stm32g4 1.0.0
 */
bool embrBootPortFlashEraseStart(
    const embrBootLayout_t *pLayout,
    uint32_t                pageNumber
);

#ifdef __cplusplus
}
#endif
