/**
 * @file FaultPlanTest.cpp
 * @brief Unit tests for FaultPlan.
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/test_support/FaultPlan.h>

#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <optional>
#include <thread>
#include <vector>

namespace
{

using embr::test_support::FaultPlan;

} // namespace

TEST(
    FaultPlanTest,
    EveryCallSucceedsWithoutAPlan
)
{
    FaultPlan plan;
    EXPECT_EQ(plan.calls("read"), 0U);
    EXPECT_EQ(plan.next("read"), std::nullopt);
    EXPECT_EQ(plan.next("read"), std::nullopt);
    EXPECT_EQ(plan.calls("read"), 2U);
}

TEST(
    FaultPlanTest,
    OnlyThePlannedCallFails
)
{
    FaultPlan plan;
    plan.failCall("read", 2U, 5);
    plan.failCall("read", 4U);
    EXPECT_EQ(plan.next("read"), std::nullopt);
    EXPECT_EQ(plan.next("read"), 5);
    EXPECT_EQ(plan.next("read"), std::nullopt);
    EXPECT_EQ(plan.next("read"), FaultPlan::kAnyError);
    EXPECT_EQ(plan.next("read"), std::nullopt);
}

TEST(
    FaultPlanTest,
    OperationsCountOnTheirOwn
)
{
    FaultPlan plan;
    plan.failCall("write", 1U);
    EXPECT_EQ(plan.next("read"), std::nullopt);
    EXPECT_EQ(plan.calls("write"), 0U);
    EXPECT_EQ(plan.next("write"), FaultPlan::kAnyError);
}

TEST(
    FaultPlanTest,
    FailsFromACallOnUnlessOneIsPlannedApart
)
{
    FaultPlan plan;
    plan.failFrom("write", 2U, 7);
    plan.failCall("write", 3U, 9);
    EXPECT_EQ(plan.next("write"), std::nullopt);
    EXPECT_EQ(plan.next("write"), 7);
    EXPECT_EQ(plan.next("write"), 9);
    EXPECT_EQ(plan.next("write"), 7);
}

TEST(
    FaultPlanTest,
    ResetForgetsThePlanAndTheCalls
)
{
    FaultPlan plan;
    plan.failFrom("write", 1U);
    EXPECT_TRUE(plan.next("write").has_value());
    plan.reset();
    EXPECT_EQ(plan.calls("write"), 0U);
    EXPECT_EQ(plan.next("write"), std::nullopt);
}

TEST(
    FaultPlanTest,
    OneCallFailsHoweverManyThreadsAsk
)
{
    constexpr size_t kThreads = 4U;
    constexpr size_t kCalls   = 500U;

    FaultPlan plan;
    plan.failCall("read", 1000U);
    std::atomic<int>         failures{0};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (size_t i = 0U; i < kThreads; ++i)
    {
        threads.emplace_back(
            [&plan, &failures]
            {
                for (size_t call = 0U; call < kCalls; ++call)
                {
                    failures += plan.next("read").has_value() ? 1 : 0;
                }
            }
        );
    }
    for (std::thread &thread : threads)
    {
        thread.join();
    }
    EXPECT_EQ(failures, 1);
    EXPECT_EQ(plan.calls("read"), kThreads * kCalls);
}
