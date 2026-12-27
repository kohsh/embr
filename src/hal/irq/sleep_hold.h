/**
 * @file sleep_hold.h
 * @brief What a sleep has to know about the rest of the HAL, kept so that it can know it
 *        without linking any of it: who needs the clocks, and whether timers and a watchdog
 *        run.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Type Definitions ==================================================== */

/** @brief The microsecond clock, for a sleep that stops it. With the chip's lock held. */
typedef struct embrHalSleepClock
{
    /** How long until the next timer: 0 if one is due, UINT64_MAX if none waits. */
    uint64_t (*nextTimerUs)(void); // NOLINT(modernize-redundant-void-arg): C
    /** Stands still from here on. */
    void (*pause)(void); // NOLINT(modernize-redundant-void-arg): C
    /** Goes on, @p us later than it stood still. */
    void (*resume)(uint64_t us);
} embrHalSleepClock_t;

/* ==== Global Variables ==================================================== */

/** @brief Reasons not to stop the clocks. Changed and read with the chip's lock held. */
extern volatile uint32_t embrHalSleepClockHolds;

/** @brief Reasons not to turn the chip off, beside those above. */
extern volatile uint32_t embrHalSleepPowerHolds;

/** @brief Set when embrHalClockStart() has started the clock; NULL before. */
extern const embrHalSleepClock_t *embrHalSleepClock;

/** @brief Whether the program has started the watchdog. A bootloader may have, too. */
extern bool embrHalSleepWatchdogOn;

/* ==== Inline Functions ==================================================== */

/** @brief With the lock held: one more needs the clocks. */
static inline void
embrHalSleepHoldClocks(
    void
)
{
    embrHalSleepClockHolds = embrHalSleepClockHolds + 1U;
}

/** @brief With the lock held: one less does. */
static inline void
embrHalSleepReleaseClocks(
    void
)
{
    embrHalSleepClockHolds = embrHalSleepClockHolds - 1U;
}

/** @brief With the lock held: holds or releases once, however often it is said. */
static inline void
embrHalSleepSetHold(
    bool *pHeld,
    bool  bHold
)
{
    if (bHold && !*pHeld)
    {
        embrHalSleepHoldClocks();
    }
    else if (!bHold && *pHeld)
    {
        embrHalSleepReleaseClocks();
    }
    *pHeld = bHold;
}
