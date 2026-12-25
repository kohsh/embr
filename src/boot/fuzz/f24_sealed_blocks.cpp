/**
 * @file f24_sealed_blocks.cpp
 * @brief F-24 fuzzer: `embrBootInfoBlockIsValid()`,
 *        `embrBootMailboxIsValid()`, `Seal`, and `Reset` against single-bit
 *        flips and independent CRC-32/MPEG-2.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/info_block.h>
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace
{

uint32_t
oracleReadU32
(
    const uint8_t *pData
)
{
    return static_cast<uint32_t>(pData[0]) |
           (static_cast<uint32_t>(pData[1]) << 8U) |
           (static_cast<uint32_t>(pData[2]) << 16U) |
           (static_cast<uint32_t>(pData[3]) << 24U);
}

uint32_t
oracleCrc32Words
(
    const void *pData,
    size_t      wordCount
)
{
    const auto *pBytes = static_cast<const uint8_t *>(pData);
    uint32_t    crc    = 0xFFFFFFFFUL;
    for (size_t i = 0U; i < wordCount; ++i)
    {
        crc ^= oracleReadU32(&pBytes[i * 4U]);
        for (int bit = 0; bit < 32; ++bit)
        {
            if ((crc & 0x80000000UL) != 0U)
            {
                crc = (crc << 1U) ^ 0x04C11DB7UL;
            }
            else
            {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

template <typename T, typename ValidateFn>
void
verifySingleBitFlipsFail
(
    const T   &sealed,
    ValidateFn validateFn
)
{
    std::array<uint8_t, sizeof(T)> raw{};
    std::memcpy(raw.data(), &sealed, sizeof(T));
    for (size_t byteIdx = 0U; byteIdx < sizeof(T); ++byteIdx)
    {
        for (unsigned bit = 0U; bit < 8U; ++bit)
        {
            auto copy      = raw;
            copy[byteIdx] ^= static_cast<uint8_t>(1U << bit);
            T mutated{};
            std::memcpy(&mutated, copy.data(), sizeof(T));
            if (validateFn(&mutated))
            {
                std::abort();
            }
        }
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    // 1. Info block: random validation + sealed single-bit sensitivity.
    {
        embrBootInfoBlock_t blk{};
        const auto          bytes = fdp.ConsumeBytes<uint8_t>(sizeof(blk));
        if (!bytes.empty())
        {
            std::memcpy(&blk, bytes.data(), bytes.size());
        }
        const bool bGot  = embrBootInfoBlockIsValid(&blk);
        const bool bWant = (blk.magic == EMBR_BOOT_INFO_BLOCK_MAGIC) &&
                           (blk.crc == oracleCrc32Words(&blk, 7U));
        if (bGot != bWant)
        {
            std::abort();
        }

        blk.magic = EMBR_BOOT_INFO_BLOCK_MAGIC;
        blk.crc   = embrBootInfoBlockComputeCrc(&blk);
        if ((blk.crc != oracleCrc32Words(&blk, 7U)) ||
            !embrBootInfoBlockIsValid(&blk))
        {
            std::abort();
        }
        verifySingleBitFlipsFail(blk, &embrBootInfoBlockIsValid);
    }

    // 2. Mailbox: random validation + Seal + Reset + single-bit sensitivity.
    {
        embrBootMailbox_t mb{};
        const auto        bytes = fdp.ConsumeBytes<uint8_t>(sizeof(mb));
        if (!bytes.empty())
        {
            std::memcpy(&mb, bytes.data(), bytes.size());
        }
        const bool bGot  = embrBootMailboxIsValid(&mb);
        const bool bWant = (mb.magic == EMBR_BOOT_MAILBOX_MAGIC) &&
                           (mb.crc == oracleCrc32Words(&mb, 15U));
        if (bGot != bWant)
        {
            std::abort();
        }

        mb.magic = EMBR_BOOT_MAILBOX_MAGIC;
        embrBootMailboxSeal(&mb);
        if ((mb.crc != oracleCrc32Words(&mb, 15U)) ||
            !embrBootMailboxIsValid(&mb))
        {
            std::abort();
        }
        verifySingleBitFlipsFail(mb, &embrBootMailboxIsValid);

        embrBootMailboxReset(&mb);
        if (!embrBootMailboxIsValid(&mb) ||
            (mb.magic != EMBR_BOOT_MAILBOX_MAGIC) || (mb.requests != 0U) ||
            (mb.crashCount != 0U) || (mb.resetCause != 0U) ||
            (mb.lastFault != 0U) || (mb.faultRecorded != 0U) ||
            (mb.bootloaderResets != 0U) || (mb.inBootloader != 0U) ||
            (mb.lastEntryReason != 0U))
        {
            std::abort();
        }
        verifySingleBitFlipsFail(mb, &embrBootMailboxIsValid);
    }

    // 3. Slot state word classification.
    {
        const auto val    = fdp.ConsumeIntegral<uint32_t>();
        const auto setVal = fdp.ConsumeIntegral<uint32_t>();
        const auto got    = embrBootSlotClassify(val, setVal);
        auto       want   = EMBR_BOOT_SLOT_WORD_TORN;
        if (val == EMBR_BOOT_SLOT_WORD_ERASED)
        {
            want = EMBR_BOOT_SLOT_WORD_UNSET;
        }
        else if (val == setVal)
        {
            want = EMBR_BOOT_SLOT_WORD_SET;
        }
        if (got != want)
        {
            std::abort();
        }
    }

    return 0;
}
