/**
 * @file time.h
 * @brief The time, waiting, and deadlines for loops that wait more than once.
 *
 * Every wait takes milliseconds and lasts at least that long, whatever the kernel's tick;
 * it may last up to two ticks longer.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief As a timeout: don't wait at all. @since os 2.0.0 */
#define EMBR_OS_NO_WAIT (0U)

#ifndef EMBR_OS_WAIT_FOREVER
/** @brief As a timeout: however long it takes. @since os 1.0.0 */
#define EMBR_OS_WAIT_FOREVER (0xFFFFFFFFU)
#endif

/* ==== Types =============================================================== */

/** @brief A point in time to be done by. Make it with embrOsDeadlineIn(). @since os 2.0.0 */
typedef struct embrOsDeadline
{
    uint64_t atMs; /**< By embrOsNowMs64(); UINT64_MAX is never. */
} embrOsDeadline_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Milliseconds since the kernel started; never starts over. From anywhere. @since os 2.0.0 */
uint64_t embrOsNowMs64(void);

/**
 * @brief Waits for @p ms. From a task.
 * @return #EMBR_OS_CONTEXT, without waiting, from an interrupt or before the kernel runs.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsSleepMs(uint32_t ms);

/**
 * @brief Waits for the next of evenly spaced points in time, without drift. From a task.
 *
 * A point that has passed isn't waited for, so a late loop catches up.
 *
 * @param pNextMs  When it went on last, at first embrOsNowMs64(). Moved on by @p periodMs.
 * @param periodMs The distance.
 * @return As embrOsSleepMs(); then @p pNextMs hasn't moved.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsSleepUntilNext(uint64_t *pNextMs, uint32_t periodMs);

/* ==== Inline Functions ==================================================== */

/** @brief embrOsNowMs64() in 32 bits, which start over after 49 days: for differences, which
 *  come out right all the same. From anywhere. @since os 2.0.0 */
static inline uint32_t
embrOsNowMs(
    void
)
{
    return (uint32_t)embrOsNowMs64();
}

/** @brief The deadline @p ms from now; #EMBR_OS_WAIT_FOREVER is never. From anywhere. @since os 2.0.0 */
static inline embrOsDeadline_t
embrOsDeadlineIn(
    uint32_t ms
)
{
    embrOsDeadline_t deadline;
    deadline.atMs =
        ms == EMBR_OS_WAIT_FOREVER ? UINT64_MAX : embrOsNowMs64() + ms;
    return deadline;
}

/** @brief What is left until @p deadline, as a timeout; 0 once it is over. From anywhere. @since os 2.0.0 */
static inline uint32_t
embrOsDeadlineLeft(
    embrOsDeadline_t deadline
)
{
    if (deadline.atMs == UINT64_MAX)
    {
        return EMBR_OS_WAIT_FOREVER;
    }
    const uint64_t now = embrOsNowMs64();
    if (now >= deadline.atMs)
    {
        return 0U;
    }
    // Never by chance the value that means for ever.
    const uint64_t left = deadline.atMs - now;
    return left < EMBR_OS_WAIT_FOREVER ? (uint32_t)left
                                       : EMBR_OS_WAIT_FOREVER - 1U;
}

/** @brief Whether @p deadline is over. From anywhere. @since os 2.0.0 */
static inline bool
embrOsDeadlineIsOver(
    embrOsDeadline_t deadline
)
{
    return embrOsDeadlineLeft(deadline) == 0U;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
