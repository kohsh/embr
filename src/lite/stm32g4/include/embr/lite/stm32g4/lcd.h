/**
 * @file lcd.h
 * @ingroup embr_lite_stm32g4
 * @brief An ST7789 panel on the board's SPI and DMA + DMAMUX1 channel:
 *        commands polled, pixels by DMA, completion polled too, so
 *        no interrupt handler depends on which channel the board wired.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32g4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Public Function Declarations ======================================== */

/** @brief Sets up the pins, SPI, DMAMUX1 and DMA, resets and wakes the panel,
 *         and turns the backlight on (about 0.4 s).
 * @since lite_stm32g4 1.0.0
 */
void embrLiteLcdInit(const embrLiteLcd_t *pLcd);

/**
 * @brief Sends @p count pixels (native RGB565, byte-swapped in place for
 *        the wire) to the window (x0, y0)-(x1, y1); returns at once while
 *        the DMA runs. @p pPixels must stay untouched until
 *        embrLiteLcdWait().
 * @since lite_stm32g4 1.0.0
 */
void embrLiteLcdWrite(
    uint16_t  x0,
    uint16_t  y0,
    uint16_t  x1,
    uint16_t  y1,
    uint16_t *pPixels,
    uint32_t  count
);

/**
 * @brief Waits for the last embrLiteLcdWrite() to leave the SPI.
 * @since lite_stm32g4 1.0.0
 */
void embrLiteLcdWait(void);

/** @brief Waits, then turns the backlight off. @since lite_stm32g4 1.0.0 */
void embrLiteLcdOff(void);
