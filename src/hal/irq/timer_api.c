/**
 * @file timer_api.c
 * @brief `timer.h` on the chip's clock and alarm, the same for every backend.
 */

/* ==== Application Includes ================================================ */
#include "chip.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static embrHalTimerQueue_t s_queue = {.pPort = &embrHalChipTimerPort};

/* ==== Function Implementations ============================================ */

uint64_t
embrHalClockUs
(
    void
)
{
    const uint32_t state = embrHalChipLock();
    const uint64_t now   = embrHalChipTimerPort.nowUs();
    embrHalChipUnlock(state);
    return now;
}

void
embrHalClockDelayUs
(
    uint32_t us
)
{
    // One more: the current microsecond is already partly over.
    const uint64_t end = embrHalClockUs() + us + 1U;
    while (embrHalClockUs() < end)
    {
    }
}

void
embrHalTimerInit
(
    embrHalTimer_t  *pTimer,
    embrHalTimerFn_t callback,
    void            *pCtx
)
{
    if (pTimer != NULL)
    {
        *pTimer = (embrHalTimer_t){.callback = callback, .pCtx = pCtx};
    }
}

embrHalStatus_t
embrHalTimerStartOnce
(
    embrHalTimer_t *pTimer,
    uint32_t        delayUs
)
{
    if (pTimer == NULL || pTimer->callback == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    embrHalTimerQueueStart(&s_queue, pTimer, delayUs, 0U);
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrHalTimerStartPeriodic
(
    embrHalTimer_t *pTimer,
    uint32_t        periodUs
)
{
    if (pTimer == NULL || pTimer->callback == NULL ||
        periodUs < EMBR_HAL_TIMER_MIN_PERIOD_US)
    {
        return EMBR_HAL_INVALID;
    }
    embrHalTimerQueueStart(&s_queue, pTimer, periodUs, periodUs);
    return EMBR_HAL_OK;
}

void
embrHalTimerStop
(
    embrHalTimer_t *pTimer
)
{
    if (pTimer != NULL)
    {
        embrHalTimerQueueStop(&s_queue, pTimer);
    }
}

bool
embrHalTimerIsRunning
(
    const embrHalTimer_t *pTimer
)
{
    if (pTimer == NULL)
    {
        return false;
    }
    const uint32_t state    = embrHalChipLock();
    const bool     bRunning = pTimer->bQueued;
    embrHalChipUnlock(state);
    return bRunning;
}

uint64_t
embrHalChipTimersNextUs
(
    void
)
{
    return embrHalTimerQueueNextUs(&s_queue);
}

void
embrHalChipTimersRearm
(
    void
)
{
    embrHalTimerQueueRearm(&s_queue);
}

void
embrHalChipTimersDue
(
    void
)
{
    embrHalTimerQueueRun(&s_queue);
}
