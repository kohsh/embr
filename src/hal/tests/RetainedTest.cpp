/**
 * @file RetainedTest.cpp
 * @brief `embr/hal/retained.h` over words that the test damages: it gives back what was saved,
 *        or nothing.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "irq/retained.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/retained.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <random>

namespace
{

constexpr std::uint32_t kWords = 20U; // As many as the STM32F411 has

std::array<std::uint32_t, kWords> words;
int writesLeft = -1; // Then the reset comes; -1: never

using Data = std::array<std::uint8_t, 13U>;

Data
someData
(
    std::uint8_t first
)
{
    Data data{};
    for (std::size_t i = 0U; i < data.size(); ++i)
    {
        data.at(i) = static_cast<std::uint8_t>(first + i);
    }
    return data;
}

class HalRetainedTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        writesLeft = -1;
        std::mt19937 rng(1U + static_cast<std::uint32_t>(words.size()));
        for (auto &word : words)
        {
            word = static_cast<std::uint32_t>(rng()); // As after power on
        }
    }
};

} // namespace

const embrHalRetainedPort_t embrHalChipRetainedPort = {
    .count = kWords,
    .read  = [](std::uint32_t index) { return words.at(index); },
    .write =
        [](std::uint32_t index, std::uint32_t value)
    {
        if (writesLeft != 0)
        {
            words.at(index)  = value;
            writesLeft      -= writesLeft > 0 ? 1 : 0;
        }
    },
};

TEST_F(
    HalRetainedTest,
    ItGivesBackWhatWasSaved
)
{
    Data loaded{};
    EXPECT_FALSE(embrHalRetainedLoad(loaded.data(), loaded.size()))
        << "nothing was";
    EXPECT_EQ(loaded, Data{});
    for (std::uint8_t round = 0U; round < 3U; ++round)
    {
        const Data saved = someData(round);
        ASSERT_TRUE(embrHalRetainedSave(saved.data(), saved.size()));
        ASSERT_TRUE(embrHalRetainedLoad(loaded.data(), loaded.size()));
        EXPECT_EQ(loaded, saved);
    }
    EXPECT_FALSE(embrHalRetainedLoad(loaded.data(), loaded.size() - 1U))
        << "another layout";
    std::array<std::uint8_t, (kWords - 2U) * 4U> most{};
    EXPECT_EQ(embrHalRetainedSize(), most.size());
    EXPECT_TRUE(embrHalRetainedSave(most.data(), most.size()));
    EXPECT_TRUE(embrHalRetainedLoad(most.data(), most.size()))
        << "also when it is all zeros";
    EXPECT_FALSE(embrHalRetainedSave(most.data(), most.size() + 1U));
    EXPECT_FALSE(embrHalRetainedSave(most.data(), 0U));
    EXPECT_FALSE(embrHalRetainedSave(nullptr, 1U));
}

TEST_F(
    HalRetainedTest,
    AnyChangedBitIsNoticed
)
{
    const Data saved = someData(7U);
    ASSERT_TRUE(embrHalRetainedSave(saved.data(), saved.size()));
    for (std::uint32_t bit = 0U; bit < (2U + 4U) * 32U; ++bit)
    {
        words.at(bit / 32U) ^= 1U << (bit % 32U);
        Data loaded{};
        EXPECT_FALSE(embrHalRetainedLoad(loaded.data(), loaded.size()))
            << "bit " << bit;
        EXPECT_EQ(loaded, Data{}) << "bit " << bit;
        words.at(bit / 32U) ^= 1U << (bit % 32U);
    }
}

/** For the bug where a reset during a save leaves half of the new and half of the old. */
TEST_F(
    HalRetainedTest,
    AResetWhileSavingLeavesNothing
)
{
    const Data before = someData(1U);
    const Data after  = someData(100U);
    for (int writes = 1; writes < 7; ++writes)
    {
        writesLeft = -1;
        ASSERT_TRUE(embrHalRetainedSave(before.data(), before.size()));
        writesLeft = writes;
        (void)embrHalRetainedSave(after.data(), after.size());
        Data loaded{};
        EXPECT_FALSE(embrHalRetainedLoad(loaded.data(), loaded.size()))
            << writes << " writes";
    }
}
