/**
 * @file hal.h
 * @ingroup embr_boot_port_rp2350
 * @brief Embr Boot's platform (#embrBootHal_t) on RP2350: SRAM-resident QSPI
 *        flash erase/program limited to the dedicated state sector and app
 *        slot, CRC-32/MPEG-2, 1 ms tick, watchdog, button, and USB CDC.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/port/rp2350/bsp.h>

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
 * @since boot_port_rp2350 1.0.0
 */
typedef void (*embrBootRp2350DisplayFn_t)(
    void                 *pCtx,
    const embrBootView_t *pView
);

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Returns the #embrBootHal_t platform for @p pBsp's board, its screen
 *        drawn by @p display (NULL for none).
 * @since boot_port_rp2350 1.0.0
 */
const embrBootHal_t *
embrBootPortHal(const embrBootBsp_t *pBsp, embrBootRp2350DisplayFn_t display);

/**
 * @brief Programs @p len bytes (256-byte page aligned) from SRAM inside the
 *        dedicated state sector or app slot; false outside them or unaligned.
 * @since boot_port_rp2350 1.0.0
 */
bool embrBootPortFlashProgram(
    const embrBootLayout_t *pLayout,
    uint32_t                address,
    const uint8_t          *pData,
    size_t                  len
);

/**
 * @brief Erases one 4 KB sector (`stateSectorIndex` or within the app slot)
 *        from SRAM; false outside the state sector and slot.
 * @since boot_port_rp2350 1.0.0
 */
bool embrBootPortFlashEraseStart(
    const embrBootLayout_t *pLayout,
    uint32_t                sectorIndex
);

#ifdef __cplusplus
}
#endif
