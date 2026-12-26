/**
 * @file RngTest.cpp
 * @brief Unit tests for the portable RNG fill loop and continuous health check
 *        in `embr/hal/rng.h`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/rng.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <vector>

namespace
{

/* ==== Internal Types ====================================================== */

struct FakeRngSource
{
    std::vector<uint32_t> words;
    std::size_t           index         = 0U;
    std::size_t           failAtIndex   = SIZE_MAX;
    embrHalStatus_t       failStatus    = EMBR_HAL_ERROR;
    uint32_t              ticksPerWord  = 0U;
    static uint32_t       sNowMs;

    static uint32_t nowMs()
    {
        return sNowMs;
    }

    static embrHalStatus_t nextWord(
        void     *pCtx,
        uint32_t *pWord,
        uint32_t  remainingMs
    )
    {
        auto *pSelf = static_cast<FakeRngSource *>(pCtx);
        if (pSelf->index == pSelf->failAtIndex)
        {
            pSelf->index++;
            return pSelf->failStatus;
        }
        if (pSelf->ticksPerWord > 0U)
        {
            if (remainingMs != EMBR_HAL_WAIT_FOREVER &&
                pSelf->ticksPerWord > remainingMs)
            {
                sNowMs += remainingMs;
                return EMBR_HAL_TIMEOUT;
            }
            sNowMs += pSelf->ticksPerWord;
        }
        if (pSelf->index >= pSelf->words.size())
        {
            return EMBR_HAL_TIMEOUT;
        }
        *pWord = pSelf->words[pSelf->index++];
        return EMBR_HAL_OK;
    }
};

uint32_t FakeRngSource::sNowMs = 0U;

} // namespace

/* ==== Tests =============================================================== */

TEST(
    HalRngTest,
    RejectsInvalidArgumentsAndAllowsZeroLength
)
{
    embrHalRngHealth_t health{};
    FakeRngSource      src{};
    std::array<uint8_t, 4> buf{0xAAU, 0xBBU, 0xCCU, 0xDDU};

    EXPECT_EQ(
        embrHalRngFillFromWords(
            nullptr, 4U, 10U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalRngFillFromWords(
            buf.data(), 4U, 10U, nullptr, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalRngFillFromWords(
            buf.data(), 4U, 10U, &health, nullptr, &src, FakeRngSource::nowMs
        ),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalRngFillFromWords(
            buf.data(), 0U, 10U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_OK
    );
    EXPECT_EQ(buf[0], 0xAAU) << "zero-length fill must leave buffer untouched";
}

TEST(
    HalRngTest,
    UnpacksLittleEndianBytesForAnyLength
)
{
    embrHalRngHealth_t health{};
    FakeRngSource      src{};
    FakeRngSource::sNowMs = 100U;
    src.words             = {0x44332211U, 0x88776655U, 0xCCBBAA99U};

    std::array<uint8_t, 10> out{};
    out.fill(0xFFU);
    ASSERT_EQ(
        embrHalRngFillFromWords(
            out.data(), 7U, 50U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_OK
    );
    EXPECT_EQ(out[0], 0x11U);
    EXPECT_EQ(out[1], 0x22U);
    EXPECT_EQ(out[2], 0x33U);
    EXPECT_EQ(out[3], 0x44U);
    EXPECT_EQ(out[4], 0x55U);
    EXPECT_EQ(out[5], 0x66U);
    EXPECT_EQ(out[6], 0x77U);
    EXPECT_EQ(out[7], 0xFFU) << "must not write past requested length";
}

TEST(
    HalRngTest,
    ContinuousHealthTestCatchesStuckOutputAndRecovers
)
{
    embrHalRngHealth_t health{};
    FakeRngSource      src{};
    FakeRngSource::sNowMs = 0U;
    src.words             = {0x12345678U, 0x12345678U, 0x9ABCDEF0U, 0x0FEDCBA9U};

    std::array<uint8_t, 8> out{};
    out.fill(0xEEU);
    EXPECT_EQ(
        embrHalRngFillFromWords(
            out.data(), out.size(), 50U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_ERROR
    );
    // Partial bytes already written before the stuck word must be wiped.
    EXPECT_EQ(out[0], 0U);
    EXPECT_EQ(out[3], 0U);

    // Health history was reset; subsequent distinct words succeed.
    EXPECT_EQ(
        embrHalRngFillFromWords(
            out.data(), out.size(), 50U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_OK
    );
    EXPECT_EQ(out[0], 0xF0U);
    EXPECT_EQ(out[4], 0xA9U);
}

TEST(
    HalRngTest,
    BackendErrorAndTimeoutClearPartialOutput
)
{
    embrHalRngHealth_t health{};
    FakeRngSource      src{};
    FakeRngSource::sNowMs = 10U;
    src.words             = {0x11223344U, 0x55667788U, 0x99AABBCCU};
    src.failAtIndex       = 1U;
    src.failStatus        = EMBR_HAL_ERROR;

    std::array<uint8_t, 8> out{};
    EXPECT_EQ(
        embrHalRngFillFromWords(
            out.data(), out.size(), 100U, &health, FakeRngSource::nextWord,
            &src, FakeRngSource::nowMs
        ),
        EMBR_HAL_ERROR
    );
    for (uint8_t b : out)
    {
        EXPECT_EQ(b, 0U);
    }

    // Timeout after first word clears the partial output too.
    src.failAtIndex  = SIZE_MAX;
    src.index        = 0U;
    src.ticksPerWord = 10U;
    EXPECT_EQ(
        embrHalRngFillFromWords(
            out.data(), out.size(), 15U, &health, FakeRngSource::nextWord, &src,
            FakeRngSource::nowMs
        ),
        EMBR_HAL_TIMEOUT
    );
    for (uint8_t b : out)
    {
        EXPECT_EQ(b, 0U);
    }
}
