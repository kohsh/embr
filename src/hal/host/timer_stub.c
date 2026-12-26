/**
 * @file timer_stub.c
 * @brief `timer.h` on the host, which has no clock to start: no timer ever runs.
 *        `src/hal/tests/TimerQueueTest.cpp` tests what the chips run.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Public Function Implementations ===================================== */

bool
embrHalClockStart
(
    const embrHalClockSource_t *pSource
)
{
    (void)pSource;
    return false;
}

uint64_t
embrHalClockUs
(
    void
)
{
    return 0U;
}

void
embrHalClockDelayUs
(
    uint32_t us
)
{
    (void)us;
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
    (void)pTimer;
    (void)delayUs;
    return EMBR_HAL_UNSUPPORTED;
}

embrHalStatus_t
embrHalTimerStartPeriodic
(
    embrHalTimer_t *pTimer,
    uint32_t        periodUs
)
{
    (void)pTimer;
    (void)periodUs;
    return EMBR_HAL_UNSUPPORTED;
}

void
embrHalTimerStop
(
    embrHalTimer_t *pTimer
)
{
    (void)pTimer;
}

bool
embrHalTimerIsRunning
(
    const embrHalTimer_t *pTimer
)
{
    (void)pTimer;
    return false;
}

void
embrHalClockIrqHandler
(
    void
)
{
}
