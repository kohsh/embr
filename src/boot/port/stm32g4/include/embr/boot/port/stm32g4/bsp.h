/**
 * @file bsp.h
 * @ingroup embr_boot_port_stm32g4
 * @brief The board support package a bootloader links in: everything about
 *        its board that Embr Boot needs on an STM32G4, in one constant.
 *
 * The port has no pin, clock or peripheral of its own: the product passes
 * its board's #embrBootBsp_t, so moving the bootloader to another STM32G4
 * board is a new BSP, not a new port.
 *
 * @defgroup embr_boot_port_stm32g4 Embr Boot Port: STM32G4 (C11 firmware)
 * @brief Embr Boot's core on the STM32G4's lite HAL (@ref embr_lite_stm32g4),
 *        configured by the board's #embrBootBsp_t.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_layout.h>
#include <embr/lite/stm32g4/types.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Everything the port needs to know about an STM32G4 board.
 * @since boot_port_stm32g4 1.0.0
 */
typedef struct embrBootG4Bsp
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
