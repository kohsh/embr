/**
 * @file TicksTest.cpp
 * @brief Milliseconds and ticks (`common/ticks.h`), at rates where a tick is a millisecond,
 *        many, or not a whole number of them.
 */

/* ==== Application Includes ================================================ */
#include "common/ticks.h"

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

namespace
{

constexpr uint32_t kMost    = 0xFFFFFFFEU;
constexpr uint32_t kRates[] = {100U, 128U, 250U, 1000U, 1024U};

/** @brief When tick @p n begins, in microseconds, on a clock that is exact. */
uint64_t
tickUs
(
    uint64_t n,
    uint32_t hz
)
{
    return (n * 1000000U) / hz;
}

} // namespace

/** For the bug where a wait ends early, or isn't one at all. */
TEST(
    OsTicksTest,
    AWaitIsNeverShorterThanAsked
)
{
    for (const uint32_t hz : kRates)
    {
        for (uint32_t ms = 1U; ms <= 3000U; ++ms)
        {
            SCOPED_TRACE(
                ::testing::Message() << ms << " ms at " << hz << " Hz"
            );
            const uint32_t ticks = embrOsTicksForWait(ms, hz, kMost);
            // Started at the very end of a tick, which then counts for nothing.
            ASSERT_GE(tickUs(ticks - 1U, hz) + 1U, ms * 1000ULL);
            // And not much longer: at most two ticks.
            ASSERT_LE(tickUs(ticks, hz), (ms * 1000ULL) + tickUs(2U, hz));
        }
        EXPECT_EQ(embrOsTicksForWait(0U, hz, kMost), 0U);
    }
    EXPECT_EQ(embrOsTicksForWait(UINT32_MAX - 1U, 1000U, kMost), kMost)
        << "never the number that means for ever";
    EXPECT_EQ(embrOsTicksForWait(UINT32_MAX - 1U, 1024U, kMost), kMost);
}

/** For the bug where a clock at 128 Hz counts 7 ms a tick. */
TEST(
    OsTicksTest,
    TheClockIsRightAtEveryRate
)
{
    for (const uint32_t hz : kRates)
    {
        EXPECT_EQ(embrOsTicksToMs(0U, hz), 0U);
        EXPECT_EQ(embrOsTicksToMs(hz, hz), 1000U) << hz;
        EXPECT_EQ(embrOsTicksToMs(hz * 86400U, hz), 86400000U)
            << "a day, " << hz;
    }
    EXPECT_EQ(embrOsTicksToMs(UINT32_MAX, 1000U), UINT32_MAX);
}

/** For the bug where each period loses the part of a tick that doesn't fit. */
TEST(
    OsTicksTest,
    APeriodDoesntDrift
)
{
    for (const uint32_t hz : kRates)
    {
        for (const uint32_t periodMs : {1U, 5U, 7U, 10U, 33U, 1000U})
        {
            SCOPED_TRACE(::testing::Message() << periodMs << " ms at " << hz);
            uint32_t tick = 0U;
            uint32_t due  = 0U;
            for (uint32_t i = 0U; i < 5000U; ++i)
            {
                due  += periodMs;
                tick += embrOsTicksUntil(embrOsTicksToMs(tick, hz), due, hz);
                ASSERT_GE(embrOsTicksToMs(tick, hz), due) << "too early";
                ASSERT_LE(tickUs(tick, hz), (due * 1000ULL) + tickUs(2U, hz))
                    << "period " << i;
            }
        }
    }
}

TEST(
    OsTicksTest,
    WhatIsLateIsntWaitedForAlsoWhenTheClockStartsOver
)
{
    EXPECT_EQ(embrOsTicksUntil(100U, 100U, 1000U), 0U);
    EXPECT_EQ(embrOsTicksUntil(101U, 100U, 1000U), 0U);
    EXPECT_EQ(embrOsTicksUntil(UINT32_MAX - 1U, 3U, 1000U), 5U);
    EXPECT_EQ(embrOsTicksUntil(3U, UINT32_MAX - 1U, 1000U), 0U);
}
