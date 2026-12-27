/**
 * @file chip.h
 * @brief What a backend provides for the shared interrupt code: its lock, and its
 *        microsecond clock with an alarm.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "timer_queue.h"

/* ==== Constants =========================================================== */

/** @brief The chip's lock, for callback slots. */
extern const embrHalIrqPort_t embrHalChipIrqPort;

/** @brief The chip's clock and alarm, for `timer_api.c`. */
extern const embrHalTimerPort_t embrHalChipTimerPort;

/* ==== Function Prototypes ================================================= */

/** @brief embrHalIrqPort_t::lock. */
uint32_t embrHalChipLock(void);

/** @brief embrHalIrqPort_t::unlock. */
void embrHalChipUnlock(uint32_t state);

/** @brief embrHalIrqPort_t::core. */
uint32_t embrHalChipCore(void);

/** @brief embrHalTimerQueueNextUs() of the chip's timers. */
uint64_t embrHalChipTimersNextUs(void);

/** @brief embrHalTimerQueueRearm() of the chip's timers. */
void embrHalChipTimersRearm(void);

/** @brief For the alarm's interrupt: calls the timers that are due. */
void embrHalChipTimersDue(void);
