/**
 * @file bsp.h
 * @ingroup embr_boot_port_rp2350
 * @brief The board support package a bootloader links in on RP2350.
 *
 * @defgroup embr_boot_port_rp2350 Embr Boot Port: RP2350 (C11 firmware)
 * @brief Embr Boot's core on the RP2350 QSPI flash, watchdog, and `usbctrl_hw`
 *        CDC-ACM runtime, configured by the board's #embrBootBsp_t.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_layout.h>
#include <embr/boot/port/rp2350/types.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Everything the RP2350 port needs to know about a board.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrBootRp2350Bsp
{
    /** @brief The flash map: the port erases and programs only the state sector and slot. */
    const embrBootLayout_t *pLayout;
    /** @brief The update-mode clock config. */
    embrLiteClock_t clock;
    /** @brief The update button. */
    embrLiteButton_t button;
    /** @brief The USB controller config. */
    embrLiteUsb_t usb;
    /** @brief The status screen, or NULL for a board without one. */
    const embrLiteLcd_t *pLcd;
} embrBootBsp_t;

#ifdef __cplusplus
}
#endif
