/**
 * @file f02_boot_session.cpp
 * @brief F-02 fuzzer: bootloader update-mode session on SimDevice (Black Pill
 *        and strict-ECC flash layouts).
 */

/* ==== Application Includes ================================================ */
#include "BootFuzzCommon.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_slot.h>
#include <embr/boot/image/image_crypto.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/reference/blackpill/board.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <vector>

namespace
{

using embr::boot::fuzz::cachedTestKey;
using embr::boot::fuzz::drainBootResponses;
using embr::boot::fuzz::oracleBootFrameEncode;
using embr::boot::fuzz::oracleCheckImageBodyAndVectors;
using embr::boot::fuzz::oracleCheckImageHeader;
using embr::boot::fuzz::oracleReadU32;
using embr::boot::fuzz::oracleWriteU32;
using embr::boot::fuzz::ProtectedSnapshot;
using embr::boot::fuzz::snapshotProtectedFlash;
using embr::boot::fuzz::strictEccLayout;
using embr::boot::fuzz::verifyProtectedFlashUnchanged;
using embr::boot::test::AppKind;
using embr::boot::test::describeBody;
using embr::boot::test::makeAppBody;
using embr::boot::test::sealHeader;
using embr::boot::test::SimDevice;

struct SessionTracker
{
    std::optional<uint32_t> activeBodySize;
    bool                    bUploadModifiedSlot = false;
    uint8_t                 nextSeq             = 1U;
};

void
verifyConsentIfUnsignedApp
(
    SimDevice              &device,
    const embrBootLayout_t &layout
)
{
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
    device.flash().read(layout.slotAddress, header.data(), header.size());
    if (oracleReadU32(header.data()) != EMBR_BOOT_IMAGE_MAGIC)
    {
        return;
    }
    const int policy = embrBootSignaturePolicy(&device.config(), header.data());
    if (policy < 0)
    {
        std::abort();
    }
    if (policy > 0)
    {
        const uint16_t stride =
            (layout.stateWordStride != 0U) ? layout.stateWordStride : 4U;
        const uint32_t addr =
            layout.stateAddress +
            embrBootSlotStateOffset(EMBR_BOOT_STATE_IDX_CONSENTED, stride);
        std::array<uint8_t, 4U> word{};
        device.flash().read(addr, word.data(), word.size());
        if (oracleReadU32(word.data()) != EMBR_BOOT_SLOT_SET_CONSENTED)
        {
            std::abort();
        }
    }
}

void
checkInvariants
(
    SimDevice               &device,
    const embrBootLayout_t  &layout,
    const ProtectedSnapshot &snap,
    const SessionTracker    &tracker
)
{
    if (device.flash().violations() != 0)
    {
        std::abort();
    }
    verifyProtectedFlashUnchanged(device.flash(), snap);
    if ((device.mode() == SimDevice::Mode::App) || tracker.bUploadModifiedSlot)
    {
        std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
        device.flash().read(layout.slotAddress, header.data(), header.size());
        const bool bMagic =
            oracleReadU32(header.data()) == EMBR_BOOT_IMAGE_MAGIC;
        if ((device.mode() == SimDevice::Mode::App) && !bMagic)
        {
            std::abort();
        }
        if (bMagic)
        {
            const embrBootConfig_t &cfg = device.config();
            if (!oracleCheckImageHeader(
                    header.data(), cfg.boardId, embrBootBodyAddress(&cfg),
                    embrBootMaxBodySize(&cfg), EMBR_BOOT_PROTOCOL_MINOR, true
                ) ||
                !oracleCheckImageBodyAndVectors(
                    device.flash(), layout, header.data(), true
                ))
            {
                std::abort();
            }
            verifyConsentIfUnsignedApp(device, layout);
        }
    }
}

void
sendGetInfoAndVerify
(
    SimDevice      &device,
    SessionTracker &tracker
)
{
    const uint8_t seq = tracker.nextSeq++;
    const auto frame  = oracleBootFrameEncode(EMBR_BOOT_CMD_GET_INFO, seq, {});
    const uint8_t delim = 0x00U;
    device.toHost().clear();
    device.hostWrite(&delim, 1U);
    device.hostWrite(frame.data(), frame.size());
    const auto replies = drainBootResponses(device.toHost());
    if (replies.size() != 1U)
    {
        std::abort();
    }
    const auto &r = replies[0];
    if ((r.type != (EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT)) ||
        (r.seq != seq) || r.payload.empty() || (r.payload[0] != EMBR_BOOT_OK))
    {
        std::abort();
    }
}

std::vector<uint8_t>
buildUploadBody
(
    const embrBootLayout_t &layout,
    size_t                  bodySize,
    uint8_t                 salt
)
{
    const uint32_t bodyAddr = layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
    return makeAppBody(
        bodySize, AppKind::Good, salt, bodyAddr, layout.ramStart
    );
}

void
handleBeginOp
(
    SimDevice              &device,
    const embrBootLayout_t &layout,
    SessionTracker         &tracker,
    FuzzedDataProvider     &fdp,
    std::vector<uint8_t>   &stagedBody
)
{
    const auto   mode     = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
    const size_t bodySize = 512U;
    stagedBody =
        buildUploadBody(layout, bodySize, fdp.ConsumeIntegral<uint8_t>());
    const uint32_t bodyAddr = layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
    auto hdrDesc = describeBody(stagedBody, EMBR_REF_BOARD_ID, bodyAddr);
    if (mode == 2U)
    {
        // Deliberately wrong boardId.
        hdrDesc.boardId ^= 1U;
    }
    const bool bSigned = (mode != 1U);
    auto hdrRaw = sealHeader(hdrDesc, bSigned ? &cachedTestKey() : nullptr, 0U);
    if (mode == 3U)
    {
        // Corrupt signature while keeping valid header CRC.
        hdrRaw[EMBR_BOOT_IMAGE_OFF_SIGNATURE] ^= 0x01U;
        embrBootImageHeaderSeal(hdrRaw.data());
    }
    else if (mode == 4U)
    {
        // Corrupt header CRC.
        hdrRaw[EMBR_BOOT_IMAGE_OFF_HEADER_CRC] ^= 0x01U;
    }

    std::vector<uint8_t> payload(EMBR_BOOT_BEGIN_REQUEST_SIZE);
    std::memcpy(payload.data(), hdrRaw.data(), hdrRaw.size());
    payload[EMBR_BOOT_IMAGE_HEADER_SIZE] =
        fdp.ConsumeBool() ? EMBR_BOOT_BEGIN_ERASE_ANYWAY : 0U;

    const uint8_t seq = tracker.nextSeq++;
    const auto frame = oracleBootFrameEncode(EMBR_BOOT_CMD_BEGIN, seq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    const auto replies = drainBootResponses(device.toHost());
    if ((device.mode() == SimDevice::Mode::Bootloader) &&
        (replies.size() == 1U))
    {
        const auto &r = replies[0];
        if ((r.type == (EMBR_BOOT_CMD_BEGIN | EMBR_BOOT_RESPONSE_BIT)) &&
            (r.seq == seq) && !r.payload.empty() &&
            (r.payload[0] == EMBR_BOOT_OK))
        {
            tracker.activeBodySize      = static_cast<uint32_t>(bodySize);
            tracker.bUploadModifiedSlot = true;
            if (fdp.ConsumeBool())
            {
                device.run(40U);
            }
        }
    }
}

void
handleWriteOp
(
    SimDevice                  &device,
    SessionTracker             &tracker,
    FuzzedDataProvider         &fdp,
    const std::vector<uint8_t> &stagedBody
)
{
    const auto bodyLen    = static_cast<uint32_t>(stagedBody.size());
    const auto offsetMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
    uint32_t   offset     = 0U;
    if (offsetMode == 0U)
    {
        offset = fdp.ConsumeIntegralInRange<uint32_t>(0U, bodyLen) & ~3U;
    }
    else if (offsetMode == 1U)
    {
        offset = bodyLen; // Right at end of declared body.
    }
    else if (offsetMode == 2U)
    {
        offset = fdp.ConsumeIntegralInRange<uint32_t>(bodyLen, bodyLen + 4096U);
    }
    else if (offsetMode == 3U)
    {
        offset = fdp.ConsumeIntegral<uint32_t>();
    }
    else
    {
        offset = fdp.ConsumeIntegralInRange<uint32_t>(0U, bodyLen + 16U);
    }

    auto dataLen = fdp.ConsumeIntegralInRange<uint16_t>(
        0U, static_cast<uint16_t>(EMBR_BOOT_MAX_WRITE_DATA)
    );
    if (fdp.ConsumeBool())
    {
        dataLen = static_cast<uint16_t>(std::max<uint16_t>(4U, dataLen & ~3U));
    }
    std::vector<uint8_t> payload(EMBR_BOOT_WRITE_HEADER_SIZE + dataLen, 0xAAU);
    oracleWriteU32(payload.data(), offset);
    if ((offset < bodyLen) && (dataLen > 0U) && fdp.ConsumeBool())
    {
        const size_t copyN = std::min<size_t>(dataLen, bodyLen - offset);
        std::memcpy(
            &payload[EMBR_BOOT_WRITE_HEADER_SIZE], &stagedBody[offset], copyN
        );
    }

    const uint8_t seq = tracker.nextSeq++;
    const auto frame = oracleBootFrameEncode(EMBR_BOOT_CMD_WRITE, seq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    const auto replies = drainBootResponses(device.toHost());
    for (const auto &r : replies)
    {
        if ((r.type != (EMBR_BOOT_CMD_WRITE | EMBR_BOOT_RESPONSE_BIT)) ||
            (r.seq != seq) || (r.payload.size() < 5U))
        {
            std::abort();
        }
        const uint8_t  status   = r.payload[0];
        const uint32_t accepted = oracleReadU32(&r.payload[1]);
        if (status == EMBR_BOOT_OK)
        {
            if (!tracker.activeBodySize.has_value())
            {
                std::abort();
            }
            const uint32_t declared = *tracker.activeBodySize;
            if ((dataLen == 0U) || ((dataLen % 4U) != 0U) ||
                ((offset % 4U) != 0U) || (offset > declared) ||
                (dataLen > (declared - offset)) || (accepted != dataLen))
            {
                std::abort();
            }
        }
        else if (accepted > dataLen)
        {
            std::abort();
        }
    }
}

void
sendSimpleCmd
(
    SimDevice                  &device,
    SessionTracker             &tracker,
    uint8_t                     cmd,
    const std::vector<uint8_t> &payload
)
{
    const uint8_t seq   = tracker.nextSeq++;
    const auto    frame = oracleBootFrameEncode(cmd, seq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    (void)drainBootResponses(device.toHost());
    if (cmd == EMBR_BOOT_CMD_ABORT)
    {
        tracker.activeBodySize.reset();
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

    const bool              bStrictEcc = fdp.ConsumeBool();
    const embrBootLayout_t *pLayout =
        bStrictEcc ? strictEccLayout() : embrRefBlackPillBoardLayout();

    SimDevice::Options opts;
    opts.seed        = fdp.ConsumeIntegral<uint32_t>();
    opts.pLayout     = pLayout;
    opts.borRaw      = fdp.ConsumeBool() ? 0U : 1U;
    opts.bRequireBor = true;
    opts.keys.emplace_back(0U, cachedTestKey().publicKey);

    SimDevice  device(opts);
    const auto snap = snapshotProtectedFlash(device.flash(), *pLayout);

    std::vector<uint8_t> stagedBody = buildUploadBody(*pLayout, 512U, 0U);
    if (fdp.ConsumeBool())
    {
        const uint32_t bodyAddr =
            pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
        const auto hdrDesc =
            describeBody(stagedBody, EMBR_REF_BOARD_ID, bodyAddr);
        const auto           hdrRaw = sealHeader(hdrDesc, &cachedTestKey(), 0U);
        std::vector<uint8_t> pkg(hdrRaw.begin(), hdrRaw.end());
        pkg.insert(pkg.end(), stagedBody.begin(), stagedBody.end());
        device.install(pkg, true);
    }

    try
    {
        device.powerOn();
        if (device.mode() != SimDevice::Mode::Bootloader)
        {
            device.resetWithButton();
        }
        if (device.mode() != SimDevice::Mode::Bootloader)
        {
            std::abort();
        }

        SessionTracker tracker;
        sendGetInfoAndVerify(device, tracker);
        checkInvariants(device, *pLayout, snap, tracker);

        const auto ops = fdp.ConsumeIntegralInRange<size_t>(0U, 40U);
        for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
        {
            const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 9U);
            switch (op)
            {
                case 0U:
                    if ((device.mode() == SimDevice::Mode::Bootloader) &&
                        (device.session().pendingAction ==
                         EMBR_BOOT_SESSION_CONTINUE))
                    {
                        sendGetInfoAndVerify(device, tracker);
                    }
                    break;
                case 1U:
                    handleBeginOp(device, *pLayout, tracker, fdp, stagedBody);
                    break;
                case 2U: handleWriteOp(device, tracker, fdp, stagedBody); break;
                case 3U:
                    sendSimpleCmd(device, tracker, EMBR_BOOT_CMD_FINISH, {});
                    break;
                case 4U:
                    sendSimpleCmd(device, tracker, EMBR_BOOT_CMD_STATUS, {});
                    break;
                case 5U:
                    sendSimpleCmd(device, tracker, EMBR_BOOT_CMD_ABORT, {});
                    break;
                case 6U:
                {
                    const uint8_t modeByte = fdp.ConsumeBool()
                                                 ? EMBR_BOOT_REBOOT_STAY
                                                 : EMBR_BOOT_REBOOT_APP;
                    sendSimpleCmd(
                        device, tracker, EMBR_BOOT_CMD_REBOOT, {modeByte}
                    );
                    break;
                }
                case 7U:
                {
                    const auto rawLen =
                        fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
                    const auto raw = fdp.ConsumeBytes<uint8_t>(rawLen);
                    device.hostWrite(raw.data(), raw.size());
                    device.toHost().clear();
                    break;
                }
                case 8U:
                {
                    const auto ms =
                        fdp.ConsumeIntegralInRange<uint32_t>(1U, 150U);
                    const auto beforeMode = device.mode();
                    device.run(ms);
                    if (device.mode() != beforeMode)
                    {
                        tracker.activeBodySize.reset();
                    }
                    break;
                }
                case 9U:
                    device.setButton(fdp.ConsumeBool());
                    if (fdp.ConsumeBool())
                    {
                        device.resetWithButton();
                        tracker.activeBodySize.reset();
                        sendGetInfoAndVerify(device, tracker);
                    }
                    break;
                default: break;
            }
            checkInvariants(device, *pLayout, snap, tracker);
        }
    }
    catch (const std::out_of_range &)
    {
        std::abort();
    }

    return 0;
}
