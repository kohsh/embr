/**
 * @file f22_boot_power_cut.cpp
 * @brief F-22 fuzzer: F-02 session operations with FakeFlash power cuts
 *        (including double cuts) across Black Pill and strict-ECC layouts.
 */

/* ==== Application Includes ================================================ */
#include "BootFuzzCommon.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_slot.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/Package.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/boot/update/Updater.h>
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

using embr::boot::Package;
using embr::boot::PackageBuilder;
using embr::boot::PackageInfo;
using embr::boot::SigningKey;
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
using embr::boot::test::makeAppBody;
using embr::boot::test::SimDevice;
using embr::boot::test::SimTransport;

constexpr uint32_t kV1Version = 0x01000000U;
constexpr uint32_t kV2Version = 0x02000000U;

struct LayoutPackages
{
    Package v1;
    Package v2;
};

SigningKey
cachedSigningKey()
{
    std::array<uint8_t, 32U> seed{};
    for (size_t i = 0U; i < seed.size(); ++i)
    {
        seed[i] = static_cast<uint8_t>(0x11U + i);
    }
    return SigningKey::fromSeed(seed);
}

LayoutPackages
makePackagesForLayout
(
    const embrBootLayout_t *pLayout
)
{
    const auto key      = cachedSigningKey();
    const auto bodyAddr = pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY;

    PackageInfo info1;
    info1.boardId     = EMBR_REF_BOARD_ID;
    info1.loadAddress = bodyAddr;
    info1.version     = kV1Version;
    auto body1 =
        makeAppBody(512U, AppKind::Good, 1U, bodyAddr, pLayout->ramStart);

    PackageInfo info2;
    info2.boardId     = EMBR_REF_BOARD_ID;
    info2.loadAddress = bodyAddr;
    info2.version     = kV2Version;
    auto body2 =
        makeAppBody(512U, AppKind::Good, 2U, bodyAddr, pLayout->ramStart);

    return {
        .v1 = PackageBuilder::build(body1, info1, key, 0U),
        .v2 = PackageBuilder::build(body2, info2, key, 0U),
    };
}

const LayoutPackages &
packagesFor
(
    bool bStrictEcc
)
{
    static const LayoutPackages kBlackPill =
        makePackagesForLayout(embrRefBlackPillBoardLayout());
    static const LayoutPackages kStrictEcc =
        makePackagesForLayout(strictEccLayout());
    return bStrictEcc ? kStrictEcc : kBlackPill;
}

void
checkBootSafety
(
    SimDevice               &device,
    const embrBootLayout_t  &layout,
    const ProtectedSnapshot &snap
)
{
    if (device.flash().violations() != 0)
    {
        std::abort();
    }
    verifyProtectedFlashUnchanged(device.flash(), snap);
    if (device.lastBoot().trialsUsed > EMBR_BOOT_SLOT_TRIALS)
    {
        std::abort();
    }
    if (device.mode() == SimDevice::Mode::App)
    {
        std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> header{};
        device.flash().read(layout.slotAddress, header.data(), header.size());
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
    }
}

void
sendBegin
(
    SimDevice               &device,
    const Package           &pkg,
    uint8_t                  flags,
    uint8_t                 &seq,
    std::optional<uint32_t> &activeBodySize,
    bool                     bAdvanceErase
)
{
    std::vector<uint8_t> payload(EMBR_BOOT_BEGIN_REQUEST_SIZE);
    std::memcpy(
        payload.data(), pkg.bytes().data(), EMBR_BOOT_IMAGE_HEADER_SIZE
    );
    payload[EMBR_BOOT_IMAGE_HEADER_SIZE] = flags;
    const uint8_t curSeq                 = seq++;
    const auto    frame =
        oracleBootFrameEncode(EMBR_BOOT_CMD_BEGIN, curSeq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    const auto replies = drainBootResponses(device.toHost());
    if ((device.mode() == SimDevice::Mode::Bootloader) &&
        (replies.size() == 1U) && !replies[0].payload.empty() &&
        (replies[0].payload[0] == EMBR_BOOT_OK))
    {
        activeBodySize = static_cast<uint32_t>(pkg.body().size());
        if (bAdvanceErase)
        {
            device.run(40U);
        }
    }
}

void
sendWrite
(
    SimDevice                     &device,
    const Package                 &pkg,
    uint32_t                       offset,
    uint16_t                       dataLen,
    uint8_t                       &seq,
    const std::optional<uint32_t> &activeBodySize
)
{
    std::vector<uint8_t> payload(EMBR_BOOT_WRITE_HEADER_SIZE + dataLen, 0xCCU);
    oracleWriteU32(payload.data(), offset);
    if ((offset < pkg.body().size()) && (dataLen > 0U))
    {
        const size_t copyN = std::min<size_t>(
            dataLen, pkg.body().size() - static_cast<size_t>(offset)
        );
        std::memcpy(
            &payload[EMBR_BOOT_WRITE_HEADER_SIZE], &pkg.body()[offset], copyN
        );
    }
    const uint8_t curSeq = seq++;
    const auto    frame =
        oracleBootFrameEncode(EMBR_BOOT_CMD_WRITE, curSeq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    const auto replies = drainBootResponses(device.toHost());
    for (const auto &r : replies)
    {
        if ((r.type != (EMBR_BOOT_CMD_WRITE | EMBR_BOOT_RESPONSE_BIT)) ||
            (r.seq != curSeq) || (r.payload.size() < 5U))
        {
            std::abort();
        }
        const uint8_t  status   = r.payload[0];
        const uint32_t accepted = oracleReadU32(&r.payload[1]);
        if (status == EMBR_BOOT_OK)
        {
            if (!activeBodySize.has_value())
            {
                std::abort();
            }
            const uint32_t declared = *activeBodySize;
            if ((dataLen == 0U) || ((dataLen % 4U) != 0U) ||
                ((offset % 4U) != 0U) || (offset > declared) ||
                (dataLen > (declared - offset)) || (accepted != dataLen))
            {
                std::abort();
            }
        }
    }
}

void
sendCmd
(
    SimDevice                  &device,
    uint8_t                     cmd,
    const std::vector<uint8_t> &payload,
    uint8_t                    &seq
)
{
    const uint8_t curSeq = seq++;
    const auto    frame  = oracleBootFrameEncode(cmd, curSeq, payload);
    device.toHost().clear();
    device.hostWrite(frame.data(), frame.size());
    (void)drainBootResponses(device.toHost());
}

void
runCutStep
(
    SimDevice               &device,
    const embrBootLayout_t  &layout,
    const ProtectedSnapshot &snap,
    const LayoutPackages    &pkgs,
    FuzzedDataProvider      &fdp,
    std::optional<uint32_t> &activeBodySize,
    uint8_t                 &seq,
    bool                    &bArmedCut2
)
{
    if (device.flash().dead())
    {
        device.powerOn();
        activeBodySize.reset();
        checkBootSafety(device, layout, snap);
        if (!bArmedCut2 && fdp.ConsumeBool())
        {
            bArmedCut2      = true;
            const auto cut2 = fdp.ConsumeIntegralInRange<uint64_t>(0U, 20U);
            device.flash().armCut(device.flash().ops() + cut2);
        }
        if (device.mode() == SimDevice::Mode::App)
        {
            device.resetWithButton();
            checkBootSafety(device, layout, snap);
        }
    }

    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 8U);
    switch (op)
    {
        case 0U:
            sendBegin(
                device, pkgs.v2,
                fdp.ConsumeBool() ? EMBR_BOOT_BEGIN_ERASE_ANYWAY : 0U, seq,
                activeBodySize, fdp.ConsumeBool()
            );
            break;
        case 1U:
        {
            const auto bodyLen = static_cast<uint32_t>(pkgs.v2.body().size());
            const auto offsetMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U);
            uint32_t   offset     = 0U;
            if (offsetMode == 0U)
            {
                offset =
                    fdp.ConsumeIntegralInRange<uint32_t>(0U, bodyLen) & ~3U;
            }
            else if (offsetMode == 1U)
            {
                offset = bodyLen;
            }
            else if (offsetMode == 2U)
            {
                offset = bodyLen - 4U;
            }
            else
            {
                offset = fdp.ConsumeIntegralInRange<uint32_t>(
                    bodyLen, bodyLen + 512U
                );
            }
            auto dataLen = fdp.ConsumeIntegralInRange<uint16_t>(
                0U, static_cast<uint16_t>(EMBR_BOOT_MAX_WRITE_DATA)
            );
            if (fdp.ConsumeBool())
            {
                dataLen = static_cast<uint16_t>(
                    std::max<uint16_t>(4U, dataLen & ~3U)
                );
            }
            sendWrite(device, pkgs.v2, offset, dataLen, seq, activeBodySize);
            break;
        }
        case 2U: sendCmd(device, EMBR_BOOT_CMD_FINISH, {}, seq); break;
        case 3U: sendCmd(device, EMBR_BOOT_CMD_STATUS, {}, seq); break;
        case 4U:
            sendCmd(device, EMBR_BOOT_CMD_ABORT, {}, seq);
            activeBodySize.reset();
            break;
        case 5U:
        {
            const auto modeByte = static_cast<uint8_t>(
                fdp.ConsumeBool() ? EMBR_BOOT_REBOOT_STAY : EMBR_BOOT_REBOOT_APP
            );
            sendCmd(device, EMBR_BOOT_CMD_REBOOT, {modeByte}, seq);
            break;
        }
        case 6U:
            device.run(fdp.ConsumeIntegralInRange<uint32_t>(1U, 64U));
            break;
        case 7U:
            device.powerOn();
            activeBodySize.reset();
            checkBootSafety(device, layout, snap);
            break;
        case 8U:
            if (device.mode() != SimDevice::Mode::Bootloader)
            {
                device.resetWithButton();
            }
            else
            {
                device.reset(EMBR_BOOT_RESET_WATCHDOG);
            }
            activeBodySize.reset();
            checkBootSafety(device, layout, snap);
            break;
        default: break;
    }
    if (device.flash().dead())
    {
        device.powerOn();
        activeBodySize.reset();
        checkBootSafety(device, layout, snap);
    }
    checkBootSafety(device, layout, snap);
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
    const LayoutPackages &pkgs = packagesFor(bStrictEcc);

    SimDevice::Options opts;
    opts.seed        = fdp.ConsumeIntegral<uint32_t>();
    opts.pLayout     = pLayout;
    opts.borRaw      = 0U;
    opts.bRequireBor = true;
    opts.keys.emplace_back(0U, cachedTestKey().publicKey);

    SimDevice  device(opts);
    const auto snap = snapshotProtectedFlash(device.flash(), *pLayout);

    try
    {
        if (fdp.ConsumeBool())
        {
            device.install(pkgs.v1.bytes(), true);
        }
        device.powerOn();
        checkBootSafety(device, *pLayout, snap);

        if (device.mode() != SimDevice::Mode::Bootloader)
        {
            device.resetWithButton();
            checkBootSafety(device, *pLayout, snap);
        }

        // Arm an initial power cut during upcoming operations.
        if (fdp.ConsumeBool())
        {
            const auto cut1 = fdp.ConsumeIntegralInRange<uint64_t>(0U, 60U);
            device.flash().armCut(device.flash().ops() + cut1);
        }

        std::optional<uint32_t> activeBodySize;
        uint8_t                 seq = 1U;
        const auto ops        = fdp.ConsumeIntegralInRange<size_t>(1U, 32U);
        bool       bArmedCut2 = false;

        for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
        {
            runCutStep(
                device, *pLayout, snap, pkgs, fdp, activeBodySize, seq,
                bArmedCut2
            );
        }

        // I-6: after any power-cut sequence, a clean retry always converges to v2.
        device.powerOn();
        checkBootSafety(device, *pLayout, snap);
        if ((device.mode() != SimDevice::Mode::App) ||
            (device.appVersion() != kV2Version))
        {
            device.resetWithButton();
            checkBootSafety(device, *pLayout, snap);
            SimTransport                 transport(device);
            embr::boot::BootloaderClient client(transport);
            embr::boot::Updater          updater(client);
            const auto                   res = updater.run(pkgs.v2);
            if (!res.ok())
            {
                std::abort();
            }
            device.run(1000U);
            checkBootSafety(device, *pLayout, snap);
            if ((device.mode() != SimDevice::Mode::App) ||
                (device.appVersion() != kV2Version))
            {
                std::abort();
            }
        }
    }
    catch (const std::out_of_range &)
    {
        std::abort();
    }

    return 0;
}
