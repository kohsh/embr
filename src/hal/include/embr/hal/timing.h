/**
 * @file timing.h
 * @brief The arithmetic between what a config asks for (Hz, a duty cycle) and
 *        what a chip's registers hold, shared by the backends.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief How a timer makes a frequency: `clock / (prescaler * counts)`.
 * @since hal 3.0.0
 */
typedef struct embrHalTimerSplit
{
    /** Divides the timer's clock, 1 or more. */
    uint32_t prescaler;
    /** Clock ticks per period after the prescaler, 2 or more. */
    uint32_t counts;
} embrHalTimerSplit_t;

/* ==== Inline Functions ==================================================== */

/**
 * @brief The smallest divider that brings @p clockHz to @p maxHz or below, or 0
 *        if @p maxHz is 0.
 * @since hal 3.0.0
 */
static inline uint32_t
embrHalDividerFor(
    uint32_t clockHz,
    uint32_t maxHz
)
{
    if (maxHz == 0U)
    {
        return 0U;
    }
    const uint32_t divider = (clockHz / maxHz) + ((clockHz % maxHz) != 0U);
    return (divider == 0U) ? 1U : divider;
}

/**
 * @brief Splits @p clockHz for a timer that repeats @p frequencyHz times a
 *        second, with as many counts per period as fit in @p maxCounts: the
 *        finest steps.
 * @return False if the timer can't: the frequency is 0, above half the clock,
 *         or needs a prescaler over @p maxPrescaler.
 * @since hal 3.0.0
 */
static inline bool
embrHalTimerSplitFor(
    uint32_t             clockHz,
    uint32_t             frequencyHz,
    uint32_t             maxPrescaler,
    uint32_t             maxCounts,
    embrHalTimerSplit_t *pSplit
)
{
    if (pSplit == NULL || frequencyHz == 0U || maxCounts < 2U)
    {
        return false;
    }
    // Rounded to the nearest whole number of clock ticks.
    const uint64_t ticks =
        ((uint64_t)clockHz + (frequencyHz / 2U)) / frequencyHz;
    const uint64_t prescaler = (ticks + maxCounts - 1U) / maxCounts;
    if (ticks < 2U || prescaler > maxPrescaler)
    {
        return false;
    }
    pSplit->prescaler = (uint32_t)prescaler;
    pSplit->counts    = (uint32_t)((ticks + (prescaler / 2U)) / prescaler);
    if (pSplit->counts > maxCounts)
    {
        pSplit->counts = maxCounts;
    }
    return true;
}

/**
 * @brief The share @p duty of @p counts, where 0xFFFF is all of them.
 * @since hal 3.0.0
 */
static inline uint32_t
embrHalDutyToCounts(
    uint16_t duty,
    uint32_t counts
)
{
    return (uint32_t)((((uint64_t)duty * counts) + 0x7FFFU) / 0xFFFFU);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
