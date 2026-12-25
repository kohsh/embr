/**
 * @file f05_boot_decision.cpp
 * @brief F-05 fuzzer: reset mailbox preparation and fast-path boot decision on
 *        Black Pill and strict-ECC flash layouts.
 */

/* ==== Application Includes ================================================ */
#include "BootFuzzCommon.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/mailbox.h>
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_boot.h>
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/core/bl_slot.h>
#include <embr/boot/image/crc32.h>
#include <embr/reference/blackpill/board.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace
{

using embr::boot::fuzz::cachedTestKey;
using embr::boot::fuzz::oracleCheckImageBodyAndVectors;
using embr::boot::fuzz::oracleCheckImageHeader;
using embr::boot::fuzz::oracleCrc32;
using embr::boot::fuzz::oracleWriteU32;
using embr::boot::fuzz::snapshotProtectedFlash;
using embr::boot::fuzz::strictEccLayout;
using embr::boot::fuzz::verifyProtectedFlashUnchanged;
using embr::boot::test::AppKind;
using embr::boot::test::describeBody;
using embr::boot::test::FakeFlash;
using embr::boot::test::makeAppBody;
using embr::boot::test::sealHeader;

struct FlashHalCtx
{
    FakeFlash *pFlash = nullptr;
};

void
halRead
(
    void    *pCtx,
    uint32_t address,
    uint8_t *pOut,
    size_t   len
)
{
    static_cast<FlashHalCtx *>(pCtx)->pFlash->read(address, pOut, len);
}

bool
halProgram
(
    void          *pCtx,
    uint32_t       address,
    const uint8_t *pData,
    size_t         len
)
{
    return static_cast<FlashHalCtx *>(pCtx)->pFlash->program(
        address, pData, len
    );
}

bool
halEraseStart
(
    void * /*pCtx*/,
    uint32_t /*eraseUnitIndex*/
)
{
    return false;
}

embrBootEraseState_t
halErasePoll
(
    void * /*pCtx*/
)
{
    return EMBR_BOOT_ERASE_ERROR;
}

uint32_t
halCrc
(
    void    *pCtx,
    uint32_t address,
    uint32_t len
)
{
    std::vector<uint8_t> buf(len);
    static_cast<FlashHalCtx *>(pCtx)->pFlash->read(address, buf.data(), len);
    return embrBootImageCrc32Update(
        EMBR_BOOT_IMAGE_CRC32_INIT, buf.data(), buf.size()
    );
}

uint32_t
halNow
(
    void * /*pCtx*/
)
{
    return 0U;
}

void
halKick
(
    void * /*pCtx*/
)
{
}

bool
halButton
(
    void * /*pCtx*/
)
{
    return false;
}

void
halWrite
(
    void * /*pCtx*/,
    const uint8_t * /*pData*/,
    size_t /*len*/
)
{
}

uint32_t
halOptionBytes
(
    void * /*pCtx*/
)
{
    return 0U;
}

bool
oracleMailboxValid
(
    const embrBootMailbox_t &mb
)
{
    if (mb.magic != EMBR_BOOT_MAILBOX_MAGIC)
    {
        return false;
    }
    const auto *pBytes = reinterpret_cast<const uint8_t *>(&mb);
    return oracleCrc32(pBytes, offsetof(embrBootMailbox_t, crc)) == mb.crc;
}

void
populateSlot
(
    FakeFlash              &flash,
    const embrBootLayout_t &layout,
    FuzzedDataProvider     &fdp
)
{
    const auto slotKind = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
    if (slotKind == 0U)
    {
        // Valid signed image, optionally damaged in header, body, or state.
        const size_t bodySize =
            fdp.ConsumeIntegralInRange<size_t>(16U, 128U) * 4U;
        const uint32_t bodyAddr = layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
        auto           body     = makeAppBody(
            bodySize, AppKind::Good, fdp.ConsumeIntegral<uint8_t>(), bodyAddr,
            layout.ramStart
        );
        auto hdrDesc = describeBody(body, EMBR_REF_BOARD_ID, bodyAddr);
        auto hdrRaw  = sealHeader(hdrDesc, &cachedTestKey(), 0U);

        const auto damage = fdp.ConsumeIntegralInRange<uint8_t>(0U, 5U);
        if (damage == 1U)
        {
            // Damage body without updating body CRC (must never jump).
            const auto off =
                fdp.ConsumeIntegralInRange<size_t>(8U, body.size() - 1U);
            body[off] ^= 0x5AU;
        }
        else if (damage == 2U)
        {
            // Damage SP or entry vector and recompute body CRC/header CRC.
            const bool badSp = fdp.ConsumeBool();
            if (badSp)
            {
                oracleWriteU32(body.data(), layout.ramStart);
            }
            else
            {
                oracleWriteU32(&body[4], bodyAddr + 2U); // Missing Thumb bit.
            }
            hdrDesc = describeBody(body, EMBR_REF_BOARD_ID, bodyAddr);
            hdrRaw  = sealHeader(hdrDesc, &cachedTestKey(), 0U);
        }
        else if (damage == 3U)
        {
            // Clear magic word.
            oracleWriteU32(hdrRaw.data(), 0xFFFFFFFFUL);
        }
        else if (damage == 4U)
        {
            // Flip a byte in header without resealing.
            const auto off  = fdp.ConsumeIntegralInRange<size_t>(4U, 255U);
            hdrRaw[off]    ^= 0x01U;
        }

        flash.poke(
            layout.slotAddress,
            std::vector<uint8_t>(hdrRaw.begin(), hdrRaw.end())
        );
        flash.poke(bodyAddr, body);
    }
    else if (slotKind == 1U)
    {
        // Random raw bytes in header + small body.
        const auto hdr = fdp.ConsumeBytes<uint8_t>(EMBR_BOOT_IMAGE_HEADER_SIZE);
        if (!hdr.empty())
        {
            flash.poke(layout.slotAddress, hdr);
        }
        const auto bodyLen = fdp.ConsumeIntegralInRange<size_t>(0U, 256U);
        const auto body    = fdp.ConsumeBytes<uint8_t>(bodyLen);
        if (!body.empty())
        {
            flash.poke(layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY, body);
        }
    }

    // Configure state words: uploadOpen, consented, trials, confirmed.
    const uint16_t stride =
        (layout.stateWordStride != 0U) ? layout.stateWordStride : 4U;
    const auto writeState = [&](embrBootStateIndex_t idx, uint32_t val)
    {
        std::vector<uint8_t> w(4U);
        oracleWriteU32(w.data(), val);
        flash.poke(
            layout.stateAddress +
                embrBootSlotStateOffset(static_cast<uint32_t>(idx), stride),
            w
        );
    };

    if (fdp.ConsumeBool())
    {
        writeState(
            EMBR_BOOT_STATE_IDX_UPLOAD_OPEN, EMBR_BOOT_SLOT_SET_UPLOAD_OPEN
        );
    }
    if (fdp.ConsumeBool())
    {
        writeState(EMBR_BOOT_STATE_IDX_CONSENTED, EMBR_BOOT_SLOT_SET_CONSENTED);
    }
    const auto confirmedMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
    if (confirmedMode == 1U)
    {
        writeState(EMBR_BOOT_STATE_IDX_CONFIRMED, EMBR_BOOT_SLOT_SET_CONFIRMED);
    }
    else if (confirmedMode == 2U)
    {
        writeState(EMBR_BOOT_STATE_IDX_CONFIRMED, 0xFFFF4F43UL); // Torn.
    }
    const auto trials = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
    for (uint8_t t = 0U; t < trials && t < EMBR_BOOT_SLOT_TRIALS; ++t)
    {
        writeState(
            static_cast<embrBootStateIndex_t>(EMBR_BOOT_STATE_IDX_TRIAL0 + t),
            EMBR_BOOT_SLOT_SET_TRIAL + t
        );
    }
}

void
populateMailbox
(
    embrBootMailbox_t  &mb,
    FuzzedDataProvider &fdp
)
{
    const bool valid = fdp.ConsumeBool();
    if (valid)
    {
        embrBootMailboxReset(&mb);
        if (fdp.ConsumeBool())
        {
            mb.requests |= EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER;
        }
        if (fdp.ConsumeBool())
        {
            mb.requests |= EMBR_BOOT_MAILBOX_REQ_FIRST_BOOT_AFTER_UPDATE;
        }
        mb.crashCount       = fdp.ConsumeIntegralInRange<uint32_t>(0U, 8U);
        mb.inBootloader     = fdp.ConsumeBool() ? 1U : 0U;
        mb.faultRecorded    = fdp.ConsumeBool() ? 1U : 0U;
        mb.bootloaderResets = fdp.ConsumeIntegralInRange<uint32_t>(0U, 3U);
        embrBootMailboxSeal(&mb);
    }
    else
    {
        const auto raw = fdp.ConsumeBytes<uint8_t>(sizeof(mb));
        std::memset(&mb, 0, sizeof(mb));
        if (!raw.empty())
        {
            std::memcpy(&mb, raw.data(), raw.size());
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

    const bool              bUseStrictEcc = fdp.ConsumeBool();
    const embrBootLayout_t *pLayout =
        bUseStrictEcc ? strictEccLayout() : embrRefBlackPillBoardLayout();

    FakeFlash flash(*pLayout, fdp.ConsumeIntegral<uint32_t>());
    populateSlot(flash, *pLayout, fdp);

    const auto protectedBefore = snapshotProtectedFlash(flash, *pLayout);

    FlashHalCtx   halCtx{&flash};
    embrBootHal_t hal{};
    hal.pCtx            = &halCtx;
    hal.flashRead       = &halRead;
    hal.flashProgram    = &halProgram;
    hal.flashEraseStart = &halEraseStart;
    hal.flashErasePoll  = &halErasePoll;
    hal.flashCrc        = &halCrc;
    hal.nowMs           = &halNow;
    hal.watchdogKick    = &halKick;
    hal.buttonDown      = &halButton;
    hal.transportWrite  = &halWrite;
    hal.optionBytes     = &halOptionBytes;

    embrBootConfig_t config{};
    embrBootConfigDefaults(&config, pLayout);
    config.boardId   = EMBR_REF_BOARD_ID;
    config.keyCount  = 1U;
    config.keyIds[0] = 0U;
    std::memcpy(config.publicKeys[0], cachedTestKey().publicKey.data(), 32U);

    embrBootMailbox_t mb{};
    populateMailbox(mb, fdp);

    static constexpr uint32_t kCauses[] = {
        EMBR_BOOT_RESET_POWER,    EMBR_BOOT_RESET_PIN,
        EMBR_BOOT_RESET_SOFTWARE, EMBR_BOOT_RESET_WATCHDOG,
        EMBR_BOOT_RESET_LOCKUP,
    };
    const uint32_t resetCause  = fdp.PickValueInArray(kCauses);
    const bool     bButtonHeld = fdp.ConsumeBool();

    const bool bPreMailboxValid = oracleMailboxValid(mb);
    const bool bPreEnterReq =
        ((resetCause & EMBR_BOOT_RESET_POWER) == 0U) && bPreMailboxValid &&
        ((mb.requests & EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER) != 0U);

    embrBootBootResult_t result{};
    try
    {
        embrBootMailboxOnReset(&mb, resetCause);
        embrBootBoot(&hal, &config, &mb, bButtonHeld, &result);
    }
    catch (const std::out_of_range &)
    {
        std::abort();
    }

    verifyProtectedFlashUnchanged(flash, protectedBefore);
    if (flash.violations() != 0)
    {
        std::abort();
    }
    if (!oracleMailboxValid(mb))
    {
        std::abort();
    }

    if (result.action == EMBR_BOOT_BOOT_JUMP)
    {
        if (bPreEnterReq || bButtonHeld || (mb.inBootloader != 0U) ||
            (result.reason != EMBR_BOOT_REASON_NONE))
        {
            std::abort();
        }
        std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
        flash.read(pLayout->slotAddress, header.data(), header.size());
        if (!oracleCheckImageHeader(
                header.data(), config.boardId, embrBootBodyAddress(&config),
                embrBootMaxBodySize(&config), EMBR_BOOT_PROTOCOL_MINOR, true
            ))
        {
            std::abort();
        }
        if (!oracleCheckImageBodyAndVectors(
                flash, *pLayout, header.data(), false
            ))
        {
            std::abort();
        }
        const uint32_t bodyAddr = embrBootBodyAddress(&config);
        const uint32_t bodySize = embr::boot::fuzz::oracleReadU32(
            &header[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]
        );
        const uint32_t entryAddr = result.entry & ~1UL;
        if ((result.stackPointer <= pLayout->ramStart) ||
            (result.stackPointer > pLayout->mailboxAddress) ||
            ((result.stackPointer & 7U) != 0U) || ((result.entry & 1U) == 0U) ||
            (entryAddr < bodyAddr) || (entryAddr >= (bodyAddr + bodySize)))
        {
            std::abort();
        }
        if (result.bAppConfirmed &&
            (mb.crashCount >= EMBR_BOOT_MAILBOX_CRASH_LIMIT))
        {
            std::abort();
        }
        if (!result.bAppConfirmed &&
            ((result.trialsUsed == 0U) ||
             (result.trialsUsed > EMBR_BOOT_SLOT_TRIALS)))
        {
            std::abort();
        }
    }
    else
    {
        if (mb.inBootloader != 1U)
        {
            std::abort();
        }
    }

    return 0;
}
