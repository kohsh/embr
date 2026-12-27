/**
 * @file timer_queue.h
 * @brief Any number of timers on one hardware alarm: what is behind `timer.h` on
 *        every chip.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "irq_port.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/timer.h>

/* ==== Type Definitions ==================================================== */

/** @brief The chip's clock and its alarm. */
typedef struct embrHalTimerPort
{
    embrHalIrqPort_t irq;
    /** Microseconds; only goes up. Called with the lock held. */
    uint64_t (*nowUs)(void); // NOLINT(modernize-redundant-void-arg): C
    /**
     * Raises the alarm's interrupt at @p dueUs, or at once if that is past, in place
     * of the alarm set before. It may come early. Called with the lock held.
     */
    void (*setAlarm)(uint64_t dueUs);
} embrHalTimerPort_t;

/** @brief The timers that are waiting, the next one first. */
typedef struct embrHalTimerQueue
{
    const embrHalTimerPort_t *pPort;
    embrHalTimer_t           *pFirst;
    /** The timer whose callback runs, and on which core, counted from 1. */
    const embrHalTimer_t *pCurrent;
    volatile uint32_t     running;
} embrHalTimerQueue_t;

/* ==== Function Prototypes ================================================= */

/** @brief Starts @p pTimer @p delayUs from now, then every @p periodUs if that isn't 0. */
void embrHalTimerQueueStart(
    embrHalTimerQueue_t *pQueue,
    embrHalTimer_t      *pTimer,
    uint32_t             delayUs,
    uint32_t             periodUs
);

/** @brief embrHalTimerStop(). */
void embrHalTimerQueueStop(embrHalTimerQueue_t *pQueue, embrHalTimer_t *pTimer);

/** @brief Lock held: how long until the first timer; 0 if it is due, UINT64_MAX if none. */
uint64_t embrHalTimerQueueNextUs(const embrHalTimerQueue_t *pQueue);

/** @brief Lock held: sets the alarm again, after the clock has jumped. */
void embrHalTimerQueueRearm(const embrHalTimerQueue_t *pQueue);

/** @brief The alarm's interrupt: calls every timer that is due, and sets the next alarm. */
void embrHalTimerQueueRun(embrHalTimerQueue_t *pQueue);
