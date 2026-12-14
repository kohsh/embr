/**
 * @file bsp.h
 * @ingroup embr_boot_port_stm32f4
 * @brief The board support package a bootloader links in: everything about
 *        its board that Embr Boot needs on an STM32F4, in one constant.
 *
 * The port has no pin, clock or peripheral of its own: the product passes
 * its board's #embrBootBsp_t (see the reference board's
 * `reference/blackpill_bsp/bsp.c`), so moving the bootloader to another
 * STM32F4 board is a new BSP, not a new port.
 *
 * @defgroup embr_boot_port_stm32f4 Embr Boot Port: STM32F4 (C11 firmware)
 * @brief Embr Boot's core on the STM32F4's lite HAL (@ref embr_lite_stm32f4),
 *        configured by the board's #embrBootBsp_t.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_layout.h>
#include <embr/lite/stm32f4/types.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Everything the port needs to know about a board.
 * @since boot_port_stm32f4 1.0.0
 */
typedef struct embrBootBsp
{
    /** @brief The flash map: the port erases and programs only the slot. */
    const embrBootLayout_t *pLayout;
    /** @brief The update-mode clocks. */
    embrLiteClock_t clock;
    /** @brief The update button. */
    embrLiteButton_t button;
    /** @brief The USB port. */
    embrLiteUsb_t usb;
    /** @brief The status screen, or NULL for a board without one. */
    const embrLiteLcd_t *pLcd;
} embrBootBsp_t;

#ifdef __cplusplus
}
#endif
