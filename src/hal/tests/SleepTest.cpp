/**
 * @file SleepTest.cpp
 * @brief embrHalSleepUntil() on a core whose interrupts the test chooses. That an interrupt
 *        between the question and the stop still wakes the real core is what
 *        examples/sleep shows.
 */

/* ==== Application Includes ================================================ */
#include "FakeTick.h"

extern "C"
{
#include "irq/sleep.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/sleep.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

namespace
{

using embr::hal::test::nowMs;

/** @brief A core that every wake-up of takes a millisecond: only the tick interrupts. */
struct Core
{
    int  sleeps         = 0;
    int  questions      = 0;
    bool bInterruptsOff = false;
    /** The sleep whose interrupt brings what the program waits for; 0: none does. */
    int  comesAt = 0;
    bool bCame   = false;
};

Core core;

bool
came
(
    void *pCtx
)
{
    auto *pCore = static_cast<Core *>(pCtx);
    pCore->questions++;
    EXPECT_TRUE(pCore->bInterruptsOff) << "an interrupt could come after this";
    return pCore->bCame;
}

embrHalStatus_t
sleepWith
(
    int      comesAt,
    uint32_t timeoutMs
)
{
    core         = Core{};
    core.comesAt = comesAt;
    core.bCame   = comesAt < 0;
    return embrHalSleepUntil(&came, &core, timeoutMs);
}

} // namespace

/** @brief The chip's part. */
bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    core.bInterruptsOff = true;
    const bool bOver    = isOver(pCtx);
    core.bInterruptsOff = false;
    if (!bOver)
    {
        core.sleeps++;
        nowMs++;
        core.bCame = core.sleeps == core.comesAt;
    }
    return bOver;
}

TEST(
    HalSleepTest,
    ItSleepsOnlyWhileThereIsNothingToDo
)
{
    EXPECT_EQ(sleepWith(-1, 0U), EMBR_HAL_OK) << "it has come already";
    EXPECT_EQ(core.sleeps, 0);
    EXPECT_EQ(sleepWith(1, 10U), EMBR_HAL_OK);
    EXPECT_EQ(core.sleeps, 1);
    EXPECT_EQ(sleepWith(5000, EMBR_HAL_WAIT_FOREVER), EMBR_HAL_OK);
    EXPECT_EQ(core.sleeps, 5000);
    EXPECT_EQ(core.questions, 5001) << "once after each interrupt";
    EXPECT_EQ(embrHalSleepUntil(nullptr, nullptr, 1U), EMBR_HAL_INVALID);
}

TEST(
    HalSleepTest,
    ItGivesUpAfterItsTime
)
{
    // Also while the tick starts over at 0.
    for (const uint32_t start : {0U, 1000U, UINT32_MAX - 2U})
    {
        SCOPED_TRACE(start);
        nowMs = start;
        EXPECT_EQ(sleepWith(0, 0U), EMBR_HAL_TIMEOUT);
        EXPECT_EQ(core.sleeps, 0);
        EXPECT_EQ(sleepWith(0, 5U), EMBR_HAL_TIMEOUT);
        EXPECT_EQ(core.sleeps, 5);
        EXPECT_EQ(sleepWith(5, 5U), EMBR_HAL_OK) << "in the last moment";
    }
}
