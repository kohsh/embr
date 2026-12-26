/**
 * @file TimingTest.cpp
 * @brief Unit tests for `embr/hal/timing.h`, at the clocks and register sizes
 *        of the chips the backends run on.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/pwm.h>
#include <embr/hal/timing.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>

namespace
{

/* ==== Constants =========================================================== */

/** @brief Timer clocks: STM32F411, RP2350, STM32G474, and the ESP32s' LEDC. */
constexpr uint32_t kClocks[] = {96000000U, 150000000U, 170000000U, 80000000U};

/* ==== Helpers ============================================================= */

/** @brief The divider keeps to the limit, and a smaller one wouldn't. */
void
expectSmallestDivider
(
    uint32_t clock,
    uint32_t maxHz
)
{
    const uint64_t limit   = maxHz;
    const uint32_t divider = embrHalDividerFor(clock, maxHz);
    ASSERT_GE(divider, 1U);
    EXPECT_LE(clock, limit * divider);
    EXPECT_TRUE(divider == 1U || clock > limit * (divider - 1U));
}

/** @brief A 16-bit timer comes within a percent of @p hz. */
void
expectTimerNear
(
    uint32_t clock,
    uint32_t hz
)
{
    embrHalTimerSplit_t split{};
    ASSERT_TRUE(embrHalTimerSplitFor(clock, hz, 0x10000U, 0xFFFFU, &split));
    EXPECT_TRUE(split.prescaler >= 1U && split.prescaler <= 0x10000U);
    EXPECT_TRUE(split.counts >= 2U && split.counts <= 0xFFFFU);
    const double real = static_cast<double>(clock) /
                        (static_cast<double>(split.prescaler) * split.counts);
    EXPECT_NEAR(real, hz, hz * 0.01);
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    HalTimingTest,
    TheDividerNeverMakesTheClockTooFast
)
{
    for (const uint32_t clock : kClocks)
    {
        for (uint32_t maxHz = 1000U; maxHz < 200000000U; maxHz += maxHz / 7U)
        {
            SCOPED_TRACE(maxHz);
            expectSmallestDivider(clock, maxHz);
        }
    }
    EXPECT_EQ(embrHalDividerFor(96000000U, 96000000U), 1U);
    EXPECT_EQ(embrHalDividerFor(96000000U, 95999999U), 2U);
    EXPECT_EQ(embrHalDividerFor(96000000U, 0U), 0U);
}

TEST(
    HalTimingTest,
    ATimerComesWithinAPercentOfEveryFrequency
)
{
    for (const uint32_t clock : kClocks)
    {
        for (uint32_t hz = 10U; hz <= clock / 200U; hz += (hz / 9U) + 1U)
        {
            SCOPED_TRACE(hz);
            expectTimerNear(clock, hz);
        }
    }
}

TEST(
    HalTimingTest,
    ATimerKeepsTheFinestSteps
)
{
    embrHalTimerSplit_t split{};
    ASSERT_TRUE(
        embrHalTimerSplitFor(96000000U, 20000U, 0x10000U, 0xFFFFU, &split)
    );
    EXPECT_EQ(split.prescaler, 1U);
    EXPECT_EQ(split.counts, 4800U);
    // 96 MHz / 50 Hz is 1 920 000 ticks: 30 is the least that fits 16 bits.
    ASSERT_TRUE(
        embrHalTimerSplitFor(96000000U, 50U, 0x10000U, 0xFFFFU, &split)
    );
    EXPECT_EQ(split.prescaler, 30U);
    EXPECT_EQ(split.counts, 64000U);
}

TEST(
    HalTimingTest,
    RefusesWhatATimerCantDo
)
{
    embrHalTimerSplit_t split{};
    EXPECT_FALSE(embrHalTimerSplitFor(96000000U, 0U, 256U, 0xFFFFU, &split));
    EXPECT_FALSE(
        embrHalTimerSplitFor(96000000U, 90000000U, 256U, 0xFFFFU, &split)
    ) << "less than two ticks a period";
    EXPECT_FALSE(embrHalTimerSplitFor(150000000U, 5U, 255U, 0xFFFFU, &split))
        << "the RP2350's divider ends at 255";
    EXPECT_FALSE(embrHalTimerSplitFor(96000000U, 1000U, 256U, 1U, &split));
    EXPECT_FALSE(
        embrHalTimerSplitFor(96000000U, 1000U, 256U, 0xFFFFU, nullptr)
    );
}

TEST(
    HalTimingTest,
    DutyReachesBothEndsAndNeverGoesBack
)
{
    for (const uint32_t counts : {2U, 100U, 4800U, 0xFFFFU, 1U << 20U})
    {
        EXPECT_EQ(embrHalDutyToCounts(0U, counts), 0U);
        EXPECT_EQ(embrHalDutyToCounts(EMBR_HAL_PWM_DUTY_FULL, counts), counts);
        uint32_t last = 0U;
        for (uint32_t duty = 0U; duty <= 0xFFFFU; duty += 13U)
        {
            const uint32_t now =
                embrHalDutyToCounts(static_cast<uint16_t>(duty), counts);
            ASSERT_GE(now, last);
            last = now;
        }
    }
    EXPECT_EQ(embrHalDutyToCounts(0x8000U, 100U), 50U);
}
