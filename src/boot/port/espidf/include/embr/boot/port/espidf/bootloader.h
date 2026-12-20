/**
 * @file bootloader.h
 * @ingroup embr_boot_port_espidf
 * @brief What a product gives Embr Boot's ESP-IDF 2nd-stage bootloader: its
 *        board and its boot configuration.
 *
 * The product compiles a definition of embrBootEspidfConfigure() into the
 * bootloader (`EMBR_ESPIDF_BOOTLOADER_SOURCES`) and into its update-mode
 * app, so both decide alike.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/port/espidf/bsp.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Defined by the product: fills @p pConfig (from
 *        embrBootConfigDefaults() with the board's layout) and returns the
 *        board.
 * @since boot_port_espidf 1.0.0
 */
const embrBootBsp_t *embrBootEspidfConfigure(embrBootConfig_t *pConfig);

#ifdef __cplusplus
}
#endif
