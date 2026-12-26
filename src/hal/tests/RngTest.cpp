/**
 * @file RngTest.cpp
 * @brief Random bytes from random words (`rng/rng_source.c`): the bytes, the time, and
 *        that nothing is left when the generator fails.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "../rng/rng_source.h"
}

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <vector>

namespace
{

/* ==== A Generator ========================================================= */

/** @brief What the generator gives, and what was done to it. */
struct Generator
{
    std::vector<uint32_t> words;
    size_t                next        = 0U;
    uint32_t              nowMs       = 1000U;
    uint32_t              msPerWord   = 0U;
    embrHalStatus_t       startStatus = EMBR_HAL_OK;
    /** The answer in place of word number `failAt`. */
    size_t          failAt  = SIZE_MAX;
    embrHalStatus_t failure = EMBR_HAL_ERROR;
    int             starts  = 0;
    int             ends    = 0;
} g_chip; // NOLINT(readability-identifier-naming)

constexpr embrHalRngPort_t kPort = {
    .start =
        []
    {
        g_chip.starts++;
        return g_chip.startStatus;
    },
    .word =
        [](uint32_t *pWord, uint32_t withinMs)
    {
        const size_t at = g_chip.next++;
        if (at == g_chip.failAt)
        {
            return g_chip.failure;
        }
        if (g_chip.msPerWord > withinMs)
        {
            g_chip.nowMs += withinMs;
            return EMBR_HAL_TIMEOUT;
        }
        g_chip.nowMs += g_chip.msPerWord;
        *pWord        = g_chip.words.at(at);
        return EMBR_HAL_OK;
    },
    .end            = [] { g_chip.ends++; },
    .bStartEachTime = false,
    .nowMs          = [] { return g_chip.nowMs; },
};

/** @brief A fresh generator, and a buffer that holds something else. */
class HalRngTest : public ::testing::Test
{
  protected:
    HalRngTest()
    {
        g_chip       = Generator{};
        g_chip.words = {0x44332211U, 0x88776655U, 0xCCBBAA99U, 0x01020304U};
        m_out.fill(0xEEU);
    }

    embrHalStatus_t fill(
        size_t   len,
        uint32_t timeoutMs = 100U
    )
    {
        return embrHalRngSourceFill(&m_source, m_out.data(), len, timeoutMs);
    }

    void expectWiped(
        size_t len
    ) const
    {
        for (size_t i = 0U; i < m_out.size(); ++i)
        {
            EXPECT_EQ(m_out.at(i), i < len ? 0U : 0xEEU) << "byte " << i;
        }
    }

    embrHalRngSource_t      m_source{.pPort    = &kPort,
                                     .bStarted = false,
                                     .bHasLast = false,
                                     .last     = 0U};
    std::array<uint8_t, 12> m_out{};
};

} // namespace

/* ==== Tests =============================================================== */

TEST_F(
    HalRngTest,
    EachWordGivesFourBytesAndTheLastFewer
)
{
    ASSERT_EQ(fill(6U), EMBR_HAL_OK);
    EXPECT_EQ(
        m_out,
        (std::array<uint8_t, 12>{0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U,
                                 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU, 0xEEU})
    );
    ASSERT_EQ(fill(1U), EMBR_HAL_OK);
    EXPECT_EQ(m_out[0], 0x99U) << "what is left of a word isn't used again";
    EXPECT_EQ(g_chip.starts, 1);
    EXPECT_EQ(g_chip.ends, 2);
}

/** For the bug where a failure leaves the caller's old bytes, which look random. */
TEST_F(
    HalRngTest,
    AFailureWipesTheWholeBuffer
)
{
    for (size_t at = 0U; at < 3U; ++at)
    {
        SCOPED_TRACE(at);
        g_chip.next   = 0U;
        g_chip.failAt = at;
        m_out.fill(0xEEU);
        EXPECT_EQ(fill(10U), EMBR_HAL_ERROR);
        expectWiped(10U);
    }
    EXPECT_EQ(g_chip.starts, 3) << "started again after each error";
    g_chip.failAt = SIZE_MAX;
    g_chip.next   = 0U;
    EXPECT_EQ(fill(10U), EMBR_HAL_OK);
}

TEST_F(
    HalRngTest,
    TheSameWordTwiceIsAnError
)
{
    g_chip.words = {5U, 6U, 6U, 7U, 7U, 8U};
    EXPECT_EQ(fill(12U), EMBR_HAL_ERROR);
    expectWiped(12U);
    // Not across a restart, though: the next word is 7, then 7 again.
    EXPECT_EQ(fill(4U), EMBR_HAL_OK);
    EXPECT_EQ(fill(4U), EMBR_HAL_ERROR) << "also between two calls";
}

TEST_F(
    HalRngTest,
    TheTimeIsForAllOfIt
)
{
    g_chip.msPerWord = 40U;
    EXPECT_EQ(fill(12U, 120U), EMBR_HAL_OK);
    g_chip.next = 0U;
    EXPECT_EQ(fill(12U, 119U), EMBR_HAL_TIMEOUT);
    expectWiped(12U);
    g_chip.next = 0U;
    EXPECT_EQ(fill(12U, EMBR_HAL_WAIT_FOREVER), EMBR_HAL_OK);
}

TEST_F(
    HalRngTest,
    AGeneratorThatDoesntStartGivesNothing
)
{
    g_chip.startStatus = EMBR_HAL_BUSY;
    EXPECT_EQ(fill(4U), EMBR_HAL_BUSY);
    expectWiped(4U);
    EXPECT_EQ(g_chip.ends, 0);
    g_chip.startStatus = EMBR_HAL_OK;
    EXPECT_EQ(fill(4U), EMBR_HAL_OK);
}
