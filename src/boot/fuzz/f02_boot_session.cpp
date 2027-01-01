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
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace
{

using embr::boot::fuzz::cachedTestKey;
using embr::boot::fuzz::drainBootResponses;
using embr::boot::fuzz::FlashSnapshot;
using embr::boot::fuzz::flashUnchanged;
using embr::boot::fuzz::oracleBootFrameEncode;
using embr::boot::fuzz::oracleCheckImageBodyAndVectors;
using embr::boot::fuzz::oracleCheckImageHeader;
using embr::boot::fuzz::oracleReadU32;
using embr::boot::fuzz::oracleWriteU32;
using embr::boot::fuzz::pickLayout;
using embr::boot::fuzz::snapshotFlash;
using embr::boot::fuzz::verifyProtectedFlashUnchanged;
using embr::boot::sim::AppKind;
using embr::boot::sim::makeAppBody;
using embr::boot::sim::SimDevice;
using embr::boot::test::describeBody;
using embr::boot::test::sealHeader;

constexpr uint32_t kBodySize = 512U;

struct SessionTracker
{
    std::optional<uint32_t> activeBodySize;
    bool                    bUploadModifiedSlot = false;
    uint8_t                 nextSeq             = 1U;
    /** The app installed at the start, until something may replace it. */
    std::optional<FlashSnapshot> app;
    /** An unsigned image was offered: only a press of the button lets it in. */
    bool bAwaitingConsent = false;
};

/** @brief What BEGIN is offered. */
enum class Offer : uint8_t
{
    Signed,
    Unsigned,
    WrongBoard,
    BadSignature,
    BadHeaderCrc,
    WrongBodyHash, /**< Signed, and its CRC is right: only FINISH can tell. */
};

struct Image
{
    std::vector<uint8_t>                             body;
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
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
    SimDevice              &device,
    const embrBootLayout_t &layout,
    FlashSnapshot          &snap,
    const SessionTracker   &tracker
)
{
    if (device.flash().violations() != 0)
    {
        std::abort();
    }
    // The installed app survives until a valid signature or the button.
    if (tracker.app && !flashUnchanged(
                           device.flash(), layout, *tracker.app,
                           layout.slotAddress, EMBR_BOOT_IMAGE_HEADER_SIZE
                       ))
    {
        std::abort();
    }
    if (tracker.app &&
        !flashUnchanged(
            device.flash(), layout, *tracker.app,
            layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY, kBodySize
        ))
    {
        std::abort();
    }
    verifyProtectedFlashUnchanged(device.flash(), layout, snap);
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

/** @brief The image for @p offer; made once, since signing is slow. */
const Image &
imageFor
(
    const embrBootLayout_t &layout,
    Offer                   offer,
    uint8_t                 salt
)
{
    static std::map<std::tuple<const embrBootLayout_t *, Offer, uint8_t>, Image>
           images;
    Image &image = images[{&layout, offer, salt}];
    if (image.body.empty())
    {
        image.body = buildUploadBody(layout, kBodySize, salt);
        auto desc  = describeBody(
            image.body, EMBR_REF_BOARD_ID,
            layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY
        );
        if (offer == Offer::WrongBoard)
        {
            desc.boardId ^= 1U;
        }
        else if (offer == Offer::WrongBodyHash)
        {
            desc.bodyHash[31] ^= 1U;
        }
        image.header = sealHeader(
            desc, (offer == Offer::Unsigned) ? nullptr : &cachedTestKey(), 0U
        );
        if (offer == Offer::BadSignature)
        {
            image.header[EMBR_BOOT_IMAGE_OFF_SIGNATURE] ^= 0x01U;
            embrBootImageHeaderSeal(image.header.data());
        }
        else if (offer == Offer::BadHeaderCrc)
        {
            image.header[EMBR_BOOT_IMAGE_OFF_HEADER_CRC] ^= 0x01U;
        }
    }
    return image;
}

/** @brief The button goes down: whoever holds the device allows the image. */
void
pressButton
(
    SimDevice      &device,
    SessionTracker &tracker
)
{
    device.setButton(true);
    if (tracker.bAwaitingConsent)
    {
        tracker.app.reset();
    }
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
    const auto offer =
        static_cast<Offer>(fdp.ConsumeIntegralInRange<uint8_t>(0U, 5U));
    const Image &image =
        imageFor(layout, offer, fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U));
    stagedBody         = image.body;
    const auto &hdrRaw = image.header;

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
            if ((offer == Offer::WrongBoard) ||
                (offer == Offer::BadSignature) ||
                (offer == Offer::BadHeaderCrc) ||
                (device.options().borRaw != 0U))
            {
                std::abort();
            }
            tracker.bAwaitingConsent = offer == Offer::Unsigned;
            if (!tracker.bAwaitingConsent)
            {
                tracker.app.reset();
            }
            tracker.activeBodySize      = kBodySize;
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
    const auto replies = drainBootResponses(device.toHost());
    // Bytes before the frame can make it unreadable: only an answered ABORT
    // ended the upload.
    if ((cmd == EMBR_BOOT_CMD_ABORT) && (replies.size() == 1U) &&
        (replies[0].seq == seq) && !replies[0].payload.empty() &&
        (replies[0].payload[0] == EMBR_BOOT_OK))
    {
        tracker.activeBodySize.reset();
    }
}

/** @brief Changes the signature that BEGIN accepted and wrote to flash. FINISH
 *         has to see it: it trusts only what it reads back. */
void
damageStoredSignature
(
    SimDevice &device
)
{
    const uint32_t slot = device.config().pLayout->slotAddress;
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
    device.flash().read(slot, header.data(), header.size());
    header[EMBR_BOOT_IMAGE_OFF_SIGNATURE] ^= 0x01U;
    embrBootImageHeaderSeal(header.data());
    device.flash().poke(slot, {header.begin(), header.end()});
}

/** @brief Waits out the erase, then sends the whole staged body and FINISH, as
 *         the host does. An image with a wrong hash must not be accepted. */
void
uploadAll
(
    SimDevice                  &device,
    SessionTracker             &tracker,
    const std::vector<uint8_t> &stagedBody,
    bool                        bDamageSignature
)
{
    for (int i = 0;
         (i < 200) && (device.mode() == SimDevice::Mode::Bootloader) &&
         (device.session().state == EMBR_BOOT_STATE_ERASING);
         ++i)
    {
        device.run(20U);
    }
    constexpr uint32_t kChunk = 256U;
    for (uint32_t offset = 0U; offset < stagedBody.size(); offset += kChunk)
    {
        std::vector<uint8_t> payload(EMBR_BOOT_WRITE_HEADER_SIZE + kChunk);
        oracleWriteU32(payload.data(), offset);
        std::memcpy(
            &payload[EMBR_BOOT_WRITE_HEADER_SIZE], &stagedBody[offset], kChunk
        );
        sendSimpleCmd(device, tracker, EMBR_BOOT_CMD_WRITE, payload);
    }
    if (bDamageSignature && (device.mode() == SimDevice::Mode::Bootloader) &&
        (device.session().state == EMBR_BOOT_STATE_RECEIVING))
    {
        damageStoredSignature(device);
    }
    sendSimpleCmd(device, tracker, EMBR_BOOT_CMD_FINISH, {});
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    const embrBootLayout_t *pLayout = pickLayout(fdp);

    SimDevice::Options opts;
    opts.seed        = fdp.ConsumeIntegral<uint32_t>();
    opts.pLayout     = pLayout;
    opts.boardId     = EMBR_REF_BOARD_ID;
    opts.borRaw      = fdp.ConsumeBool() ? 0U : 1U;
    opts.bRequireBor = true;
    opts.keys.emplace_back(0U, cachedTestKey().publicKey);

    SimDevice device(opts);
    auto      snap = snapshotFlash(device.flash());

    const Image         &installed  = imageFor(*pLayout, Offer::Signed, 0U);
    std::vector<uint8_t> stagedBody = installed.body;
    SessionTracker       tracker;
    if (fdp.ConsumeBool())
    {
        std::vector<uint8_t> pkg(
            installed.header.size() + installed.body.size()
        );
        std::ranges::copy(installed.header, pkg.begin());
        std::ranges::copy(
            installed.body, pkg.begin() + EMBR_BOOT_IMAGE_HEADER_SIZE
        );
        device.install(pkg, true);
        tracker.app = snapshotFlash(device.flash());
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

        sendGetInfoAndVerify(device, tracker);
        checkInvariants(device, *pLayout, snap, tracker);

        const auto ops = fdp.ConsumeIntegralInRange<size_t>(0U, 40U);
        for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
        {
            const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 10U);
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
                    if (fdp.ConsumeBool())
                    {
                        pressButton(device, tracker);
                    }
                    else
                    {
                        device.setButton(false);
                    }
                    if (fdp.ConsumeBool())
                    {
                        device.resetWithButton();
                        tracker.activeBodySize.reset();
                        sendGetInfoAndVerify(device, tracker);
                    }
                    break;
                case 10U:
                    uploadAll(device, tracker, stagedBody, fdp.ConsumeBool());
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
