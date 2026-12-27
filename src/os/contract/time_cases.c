/**
 * @file time_cases.c
 * @brief What `time.h` and `kernel.h` promise.
 */

/* ==== Application Includes ================================================ */
#include "contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Static Function Implementations ===================================== */

/** For the bug where a wait is rounded down, or ends with the tick that runs already. */
static void
s_sleepsAreLongEnough
(
    void
)
{
    static const uint32_t kTimes[] = {1U, 2U, 5U, 13U};
    for (size_t i = 0U; i < sizeof kTimes / sizeof kTimes[0]; ++i)
    {
        for (uint32_t round = 0U; round < 20U; ++round)
        {
            const uint64_t startUs = embrOsContractNowUs();
            CONTRACT_STATUS(embrOsSleepMs(kTimes[i]), EMBR_OS_OK);
            CONTRACT_REQUIRE(
                embrOsContractNowUs() - startUs >= kTimes[i] * 1000ULL
            );
        }
    }
}

static void
s_pointsInTimeDontDrift
(
    void
)
{
    uint64_t       next    = embrOsNowMs64();
    const uint64_t startMs = next;
    for (uint32_t i = 0U; i < 40U; ++i)
    {
        CONTRACT_STATUS(embrOsSleepUntilNext(&next, 7U), EMBR_OS_OK);
        CONTRACT_REQUIRE(embrOsNowMs64() >= next);
    }
    CONTRACT_REQUIRE(next == startMs + (40ULL * 7U));
}

static void
s_deadlinesRunOut
(
    void
)
{
    const embrOsDeadline_t end  = embrOsDeadlineIn(60U);
    uint32_t               left = embrOsDeadlineLeft(end);
    CONTRACT_REQUIRE(left <= 60U && left > 0U);
    CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsDeadlineLeft(end) <= left - 19U);
    left = embrOsDeadlineLeft(end);
    CONTRACT_STATUS(embrOsSleepMs(left + 1U), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsDeadlineIsOver(end));
    CONTRACT_REQUIRE(
        embrOsDeadlineLeft(embrOsDeadlineIn(EMBR_OS_WAIT_FOREVER)) ==
        EMBR_OS_WAIT_FOREVER
    );
}

static void
s_askFromInterrupt
(
    void *pCtx
)
{
    uint64_t next = 5U;
    bool    *pOk  = (bool *)pCtx;
    *pOk = embrOsContext() == EMBR_OS_CONTEXT_INTERRUPT && !embrOsCanWait() &&
           embrOsSleepMs(1U) == EMBR_OS_CONTEXT &&
           embrOsSleepUntilNext(&next, 1U) == EMBR_OS_CONTEXT && next == 5U &&
           embrOsTaskSelf() == NULL;
}

static void
s_interruptsCantWait
(
    void
)
{
    bool bOk = false;
    embrOsContractInterrupt(s_askFromInterrupt, &bOk);
    CONTRACT_REQUIRE(bOk);
    CONTRACT_REQUIRE(embrOsContext() == EMBR_OS_CONTEXT_TASK);
}

static void
s_readFromInterrupt
(
    void *pCtx
)
{
    *(uint64_t *)pCtx = embrOsNowMs64();
}

static void
s_timeNeverGoesBack
(
    void
)
{
    uint64_t last = embrOsNowMs64();
    for (uint32_t i = 0U; i < 200U; ++i)
    {
        uint64_t now = 0U;
        embrOsContractInterrupt(s_readFromInterrupt, &now);
        CONTRACT_REQUIRE(now >= last);
        last = embrOsNowMs64();
        CONTRACT_REQUIRE(last >= now);
    }
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsContractTimeCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"SleepsAreLongEnough", s_sleepsAreLongEnough, false},
        {"PointsInTimeDontDrift", s_pointsInTimeDontDrift, false},
        {"DeadlinesRunOut", s_deadlinesRunOut, false},
        {"InterruptsCantWait", s_interruptsCantWait, false},
        {"TimeNeverGoesBack", s_timeNeverGoesBack, false},
    };
    *pCount = sizeof kCases / sizeof kCases[0];
    return kCases;
}
