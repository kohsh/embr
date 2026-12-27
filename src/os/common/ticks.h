/**
 * @file ticks.h
 * @brief Milliseconds and a kernel's ticks: what every backend gets wrong on its own.
 *
 * Ticks are 32 bits wide, as Embr's kernels are configured. @p hz is the tick rate.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Inline Functions ==================================================== */

/** @brief The time of a tick count. Exact at any rate, also if a tick isn't whole ms. */
static inline uint32_t
embrOsTicksToMs(
    uint32_t ticks,
    uint32_t hz
)
{
    return (uint32_t)(((uint64_t)ticks * 1000U) / hz);
}

/**
 * @brief How many ticks to wait for at least @p ms. The one that runs already may be over
 *        in a moment, so it doesn't count. 0 stays 0: not at all.
 * @param ms   The time.
 * @param hz   The tick rate.
 * @param most The longest wait that isn't for ever; longer ones become this.
 */
static inline uint32_t
embrOsTicksForWait(
    uint32_t ms,
    uint32_t hz,
    uint32_t most
)
{
    if (ms == 0U)
    {
        return 0U;
    }
    const uint64_t ticks = ((((uint64_t)ms * hz) + 999U) / 1000U) + 1U;
    return ticks < most ? (uint32_t)ticks : most;
}

/**
 * @brief How many ticks until @p dueMs, seen from the start of the current tick, which is
 *        what @p nowMs says. 0 if that has passed.
 * @param nowMs embrOsTicksToMs() of the current tick.
 * @param dueMs When to go on; less than 24 days away, as both start over at 0.
 * @param hz    The tick rate.
 */
static inline uint32_t
embrOsTicksUntil(
    uint32_t nowMs,
    uint32_t dueMs,
    uint32_t hz
)
{
    const int32_t left = (int32_t)(dueMs - nowMs);
    return left <= 0 ? 0U : (uint32_t)((((uint64_t)left * hz) + 999U) / 1000U);
}
