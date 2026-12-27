/**
 * @file TimeTest.cpp
 * @brief Time, deadlines and contexts on the host's kernel, with a clock the test moves.
 */

/* ==== Library Includes ==================================================== */
#include <embr/os/host.h>
#include <embr/os/os.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <cstdint>
#include <set>
#include <string>
#include <thread>

namespace
{

/** @brief Time stands still unless the test moves it. */
class OsTimeTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        embrOsHostClockTakeOver();
    }
    void TearDown() override
    {
        embrOsHostClockGiveBack();
    }

    /** @brief Until @p count threads wait for the kernel. */
    static void untilWaiting(
        std::uint32_t count
    )
    {
        while (embrOsHostWaiting() != count)
        {
            std::this_thread::yield();
        }
    }
};

} // namespace

/* ==== Tests =============================================================== */

/** For the bug where the current millisecond, half over, counts as a whole one. */
TEST_F(
    OsTimeTest,
    ASleepIsNeverTooShort
)
{
    std::atomic<bool> bAwake{false};
    std::thread       sleeper(
        [&]
        {
            EXPECT_EQ(embrOsSleepMs(10U), EMBR_OS_OK);
            bAwake = true;
        }
    );
    untilWaiting(1U);
    embrOsHostClockAdvance(10U);
    untilWaiting(1U);
    EXPECT_FALSE(bAwake.load()) << "9 ms and a bit, perhaps";
    embrOsHostClockAdvance(1U);
    sleeper.join();
    EXPECT_TRUE(bAwake.load());
    EXPECT_EQ(embrOsNowMs64(), 11U);
}

TEST_F(
    OsTimeTest,
    EvenlySpacedPointsDontDrift
)
{
    std::uint64_t next = embrOsNowMs64();
    embrOsHostClockAdvance(25U); // The loop was busy, past two points
    EXPECT_EQ(embrOsSleepUntilNext(&next, 10U), EMBR_OS_OK);
    EXPECT_EQ(embrOsSleepUntilNext(&next, 10U), EMBR_OS_OK);
    EXPECT_EQ(next, 20U);
    std::thread loop(
        [&] { EXPECT_EQ(embrOsSleepUntilNext(&next, 10U), EMBR_OS_OK); }
    );
    untilWaiting(1U);
    embrOsHostClockAdvance(5U);
    loop.join();
    EXPECT_EQ(next, 30U);
    EXPECT_EQ(embrOsSleepUntilNext(&next, 0U), EMBR_OS_INVALID);
    EXPECT_EQ(embrOsSleepUntilNext(nullptr, 10U), EMBR_OS_INVALID);
}

/** For the bug where a loop of waits stretches its timeout with every turn. */
TEST_F(
    OsTimeTest,
    ADeadlineStaysWhereItIs
)
{
    const embrOsDeadline_t end = embrOsDeadlineIn(100U);
    EXPECT_EQ(embrOsDeadlineLeft(end), 100U);
    embrOsHostClockAdvance(60U);
    EXPECT_EQ(embrOsDeadlineLeft(end), 40U);
    EXPECT_FALSE(embrOsDeadlineIsOver(end));
    embrOsHostClockAdvance(41U);
    EXPECT_EQ(embrOsDeadlineLeft(end), 0U);
    EXPECT_TRUE(embrOsDeadlineIsOver(end));

    const embrOsDeadline_t never = embrOsDeadlineIn(EMBR_OS_WAIT_FOREVER);
    embrOsHostClockAdvance(0xFFFFFFFFU);
    EXPECT_EQ(embrOsDeadlineLeft(never), EMBR_OS_WAIT_FOREVER);
    const embrOsDeadline_t far = {embrOsNowMs64() + 0xFFFFFFFFULL};
    EXPECT_EQ(embrOsDeadlineLeft(far), EMBR_OS_WAIT_FOREVER - 1U)
        << "far away isn't for ever";
}

TEST_F(
    OsTimeTest,
    AnInterruptDoesntWait
)
{
    EXPECT_TRUE(embrOsCanWait());
    embrOsHostInterruptBegin();
    embrOsHostInterruptBegin();
    embrOsHostInterruptEnd();
    EXPECT_EQ(embrOsContext(), EMBR_OS_CONTEXT_INTERRUPT);
    std::uint64_t next = 0U;
    EXPECT_EQ(embrOsSleepMs(5U), EMBR_OS_CONTEXT);
    EXPECT_EQ(embrOsSleepUntilNext(&next, 5U), EMBR_OS_CONTEXT);
    EXPECT_EQ(next, 0U);
    embrOsHostInterruptEnd();
    EXPECT_EQ(embrOsContext(), EMBR_OS_CONTEXT_TASK);
}

TEST(
    OsStatusTest,
    EveryStatusHasANameOfItsOwn
)
{
    std::set<std::string> names;
    for (int status = EMBR_OS_OK; status <= EMBR_OS_DELETED; ++status)
    {
        names.insert(embrOsStatusName(static_cast<embrOsStatus_t>(status)));
    }
    EXPECT_EQ(names.size(), 9U);
    EXPECT_EQ(names.count("unknown"), 0U);
}
