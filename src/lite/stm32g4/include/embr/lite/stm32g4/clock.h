/**
 * @file clock.h
 * @ingroup embr_lite_stm32g4
 * @brief The millisecond clock, before and after the PLL: at the reset clock
 *        (16 MHz HSI) SysTick is polled, so the fast path needs no
 *        interrupt; in update mode it interrupts every millisecond.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32g4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts SysTick at the reset clock, polled (no interrupt).
 * @since lite_stm32g4 1.0.0
 */
void embrLiteClockStartAtReset(void);

/**
 * @brief Runs SYSCLK from the crystal through the PLL (with optional Range 1
 *        Boost and HSI48 + CRS for USB), then a 1 ms SysTick interrupt.
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteClockInit(const embrLiteClock_t *pClock);

/**
 * @brief Milliseconds: since embrLiteClockStartAtReset() (counted as
 *        it is polled), or since embrLiteClockInit().
 * @since lite_stm32g4 1.0.0
 */
uint32_t embrLiteClockNowMs(void);

/** @brief Waits about @p ms milliseconds. @since lite_stm32g4 1.0.0 */
void embrLiteClockDelayMs(uint32_t ms);

/** @brief Stops SysTick (before starting an app). @since lite_stm32g4 1.0.0 */
void embrLiteClockStop(void);

#ifdef __cplusplus
}
#endif
