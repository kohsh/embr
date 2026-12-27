/**
 * @file irq/sleep.h
 * @brief What a chip provides for embrHalSleepUntil().
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/sleep.h>

/* ==== Function Prototypes ================================================= */

/**
 * @brief With this core's interrupts off, asks @p isOver, and unless it says true stops the
 *        core until an interrupt is pending. That one has run when this returns.
 * @param isOver What to ask.
 * @param pCtx   Handed to @p isOver.
 * @return What @p isOver said.
 */
bool embrHalChipSleepUnless(embrHalSleepIsOverFn_t isOver, void *pCtx);
