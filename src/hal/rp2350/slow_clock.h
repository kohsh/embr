/**
 * @file slow_clock.h
 * @brief The clock that goes on in the DORMANT state: the always-on timer in POWMAN, counting
 *        some 1000 ticks a second of the low-power oscillator.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Function Prototypes ================================================= */

/**
 * @brief Lets the timer run on the low-power oscillator, and measures a tick against the
 *        crystal, which takes about 20 ms: the first time, and when that is long ago. Not with
 *        the lock held.
 */
bool embrHalRp2350SlowStart(void);

/** @brief Waits for the next tick; its number, and in @p pUs when it came, by `time_us_64()`. */
uint64_t embrHalRp2350SlowEdge(uint64_t *pUs);

/** @brief How long @p ticks last. */
uint64_t embrHalRp2350SlowToUs(uint64_t ticks);

/** @brief How many ticks fit into @p us. */
uint64_t embrHalRp2350SlowFromUs(uint64_t us);
