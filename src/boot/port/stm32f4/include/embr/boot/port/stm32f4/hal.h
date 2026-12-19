/**
 * @file hal.h
 * @ingroup embr_boot_port_stm32f4
 * @brief Embr Boot's platform (#embrBootHal_t) on the lite HAL: flash
 *        limited to the board's app slot, the CRC unit, the 1 ms tick, the
 *        watchdog, the update button, USB CDC and the option bytes.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/port/stm32f4/bsp.h>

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
 * @since boot_port_stm32f4 1.0.0
 */
typedef void (*embrBootPortDisplayFn_t)(
    void                 *pCtx,
    const embrBootView_t *pView
);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The platform for @p pBsp's board, its screen drawn by @p display
 *        (NULL for none). One board per program: the table and @p pBsp are
 *        kept for the program's life.
 * @since boot_port_stm32f4 1.0.0
 */
const embrBootHal_t *
embrBootPortHal(const embrBootBsp_t *pBsp, embrBootPortDisplayFn_t display);

/**
 * @brief Programs @p len bytes (a 4-byte multiple) inside the app slot; false
 *        outside it, unaligned, or on a flash error.
 * @since boot_port_stm32f4 2.0.0
 */
bool embrBootPortFlashProgram(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Starts erasing the slot sector the flash controller numbers
 *        @p sectorNumber; false if it isn't one of the slot's.
 * @since boot_port_stm32f4 2.0.0
 */
bool embrBootPortFlashEraseStart(
    const embrBootLayout_t *pLayout,
    uint32_t                sectorNumber
);

#ifdef __cplusplus
}
#endif
