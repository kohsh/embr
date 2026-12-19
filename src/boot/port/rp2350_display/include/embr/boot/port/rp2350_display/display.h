/**
 * @file display.h
 * @ingroup embr_boot_port_rp2350_display
 * @brief The status screen on the board's panel (#embrLiteLcd_t): a title,
 *        two lines, a progress bar, a notice and a footer.
 *
 * @defgroup embr_boot_port_rp2350_display Embr Boot Port: RP2350 Display (C11 firmware)
 * @brief A bootloader's status screen on an ST7789 panel through the RP2350
 *        Pico SDK SPI/GPIO/PWM, drawn in 16-row bands with a 5x7 font. Opt-in.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/rp2350/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

#ifndef EMBR_BOOT_DISPLAY_MAX_WIDTH
/**
 * @brief The widest panel the band buffer holds (16 rows of it).
 * @since boot_port_rp2350_display 1.0.0
 */
#define EMBR_BOOT_DISPLAY_MAX_WIDTH 320U
#endif

/* ==== Types =============================================================== */

/**
 * @brief What the screen shows; NULL texts are left blank.
 * @since boot_port_rp2350_display 1.0.0
 */
typedef struct embrBootRp2350Screen
{
    /** @brief The heading, large. */
    const char *pTitle;
    /** @brief First line of status. */
    const char *pLine1;
    /** @brief Second line of status. */
    const char *pLine2;
    /** @brief A line for the user: drawn in the alert colour if @ref bAlert. */
    const char *pNotice;
    /** @brief True to draw @ref pNotice as an alert (an error). */
    bool bAlert;
    /** @brief The progress bar, 0-100, or -1 for none. */
    int8_t percent;
    /** @brief Small print at the bottom. */
    const char *pFooter;
} embrBootScreen_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts the panel @p pLcd (which must outlive it; about 0.4 s).
 *        False if there is none or it is wider than
 *        #EMBR_BOOT_DISPLAY_MAX_WIDTH.
 * @since boot_port_rp2350_display 1.0.0
 */
bool embrBootDisplayInit(const embrLiteLcd_t *pLcd);

/**
 * @brief Shows @p pScreen, redrawing only the bands that changed. Texts
 *        are compared by pointer, so pass the same string for the same
 *        text.
 * @since boot_port_rp2350_display 1.0.0
 */
void embrBootDisplayDraw(const embrBootScreen_t *pScreen);

/**
 * @brief Waits for the last transfer and turns the backlight off.
 * @since boot_port_rp2350_display 1.0.0
 */
void embrBootDisplayStop(void);

#ifdef __cplusplus
}
#endif
