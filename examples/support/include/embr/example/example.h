/**
 * @file example.h
 * @brief What every example starts with: a running board, a console and a
 *        verdict. The board's own part is in `support/boards/`.
 *
 * An example prints to the board's UART at 115200 baud and ends with one line,
 * `PASS` or `FAIL: <reason>`, which `embr.py --run examples` waits for.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Function Prototypes: Every Example ================================== */

/**
 * @brief Starts the clocks, the 1 kHz tick and the console, and prints @p pName.
 *        Stops here if the board doesn't start.
 */
void embrExampleInit(const char *pName);

/** @brief Prints @p pText and a line end. */
void embrExamplePrint(const char *pText);

/** @brief Prints `<pLabel>: <value>` in decimal. */
void embrExamplePrintValue(const char *pLabel, uint32_t value);

/**
 * @brief Ends the example with `FAIL: <pReason>` unless @p bOk. Doesn't return
 *        when it fails.
 */
void embrExampleRequire(bool bOk, const char *pReason);

/**
 * @brief From an OS's fatal handler, before anything else here: printing takes no lock from
 *        now on, as whoever holds it won't run again.
 */
void embrExampleFatal(void);

/** @brief Ends the example with `PASS`. Doesn't return. */
EMBR_HAL_NORETURN void embrExamplePass(void);

/** @brief The board's LED, off; true level means lit, whatever the wiring. */
void embrExampleLedInit(void);

/** @brief Lights the LED or turns it off. */
void embrExampleLedSet(bool bOn);

/* ==== Function Prototypes: A Board Provides =============================== */

/** @brief Starts the clocks and the tick. */
bool embrExampleBoardStart(void);

/** @brief Opens the console's UART. */
bool embrExampleBoardConsoleInit(void);

/** @brief Writes @p len bytes to the console and waits for them. */
void embrExampleBoardConsoleWrite(const uint8_t *pData, uint16_t len);

/** @brief The LED's pin, and in @p pActiveLow whether low lights it. */
const embrHalGpioConfig_t *embrExampleBoardLed(bool *pActiveLow);

#ifdef __cplusplus
}
#endif
