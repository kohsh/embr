/**
 * @file f19_update.cpp
 * @brief F-19 fuzzer: `Updater::run()` against `SimDevice` through
 *        `FaultyTransport` (drops, corruption, delays), followed by a clean
 *        retry that must succeed.
 */

/* ==== Application Includes ================================================ */
#include "BootFuzzCommon.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/FaultyTransport.h>
#include <embr/boot/contract/slot_layout.h>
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
#include <stdexcept>
#include <vector>

namespace
{

using embr::boot::BootloaderClient;
using embr::boot::ByteTransport;
using embr::boot::ClientOptions;
using embr::boot::FaultyTransport;
using embr::boot::Package;
using embr::boot::PackageBuilder;
using embr::boot::PackageInfo;
using embr::boot::SigningKey;
using embr::boot::Updater;
using embr::boot::UpdaterOptions;
using embr::boot::fuzz::cachedTestKey;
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

struct FaultPlan
{
    uint16_t corruptWriteAt = 0xFFFFU;
    uint16_t corruptDataAt  = 0xFFFFU;
    uint16_t dropAt         = 0xFFFFU;
    uint16_t delayWriteAt   = 0xFFFFU;
    uint16_t dropReadAt     = 0xFFFFU;
    uint16_t corruptReadAt  = 0xFFFFU;
    uint16_t delayMs        = 0U;
};

class ScriptedFaultTransport : public ByteTransport
{
  public:
    ScriptedFaultTransport(
        FaultyTransport &faulty,
        SimDevice       &device,
        const FaultPlan &plan
    )
    : m_faulty(faulty), m_device(device), m_plan(plan)
    {
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        ++m_writes;
        if (m_writes == m_plan.corruptWriteAt)
        {
            m_faulty.corruptNextWrite();
        }
        if (m_writes == m_plan.corruptDataAt)
        {
            m_faulty.corruptNextWriteData();
        }
        if (m_writes == m_plan.dropAt)
        {
            m_faulty.dropLink();
        }
        if ((m_writes == m_plan.delayWriteAt) && (m_plan.delayMs > 0U))
        {
            m_device.run(m_plan.delayMs);
        }
        m_faulty.write(data);
    }

    size_t read(
        std::span<uint8_t>        buffer,
        std::chrono::milliseconds timeout
    ) override
    {
        ++m_reads;
        const size_t n = m_faulty.read(buffer, timeout);
        if ((n > 0U) && (m_reads == m_plan.dropReadAt))
        {
            return 0U;
        }
        if ((n > 0U) && (m_reads == m_plan.corruptReadAt))
        {
            buffer[n / 2U] ^= 0x20U;
        }
        return n;
    }

    void sleep(
        std::chrono::milliseconds duration
    ) override
    {
        m_faulty.sleep(duration);
    }

  private:
    FaultyTransport &m_faulty;
    SimDevice       &m_device;
    FaultPlan        m_plan;
    uint16_t         m_writes = 0U;
    uint16_t         m_reads  = 0U;
};

void
verifyDeviceHoldsExactPackage
(
    SimDevice              &device,
    const embrBootLayout_t &layout,
    const Package          &pkg
)
{
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> hdr{};
    device.flash().read(layout.slotAddress, hdr.data(), hdr.size());
    if (std::memcmp(hdr.data(), pkg.headerBytes().data(), hdr.size()) != 0)
    {
        std::abort();
    }
    std::vector<uint8_t> body(pkg.body().size());
    device.flash().read(
        layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY, body.data(), body.size()
    );
    if (std::memcmp(body.data(), pkg.body().data(), body.size()) != 0)
    {
        std::abort();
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
    const LayoutPackages &pkgs = packagesFor(bStrictEcc);

    SimDevice::Options opts;
    opts.seed        = fdp.ConsumeIntegral<uint32_t>();
    opts.pLayout     = pLayout;
    opts.borRaw      = 0U;
    opts.bRequireBor = true;
    opts.keys.emplace_back(0U, cachedTestKey().publicKey);

    SimDevice         device(opts);
    ProtectedSnapshot snap = snapshotProtectedFlash(device.flash(), *pLayout);

    if (fdp.ConsumeBool())
    {
        device.install(pkgs.v1.bytes(), fdp.ConsumeBool());
    }
    device.powerOn();
    if (device.mode() != SimDevice::Mode::Bootloader)
    {
        device.resetWithButton();
    }

    FaultPlan plan;
    plan.corruptWriteAt = fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U);
    plan.corruptDataAt  = fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U);
    plan.dropAt         = fdp.ConsumeBool()
                              ? fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U)
                              : 0xFFFFU;
    plan.delayWriteAt   = fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U);
    plan.dropReadAt     = fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U);
    plan.corruptReadAt  = fdp.ConsumeIntegralInRange<uint16_t>(1U, 20U);
    plan.delayMs        = fdp.ConsumeIntegralInRange<uint16_t>(0U, 30U);

    ClientOptions clientOpts;
    clientOpts.responseTimeout = std::chrono::milliseconds(15);
    clientOpts.finishTimeout   = std::chrono::milliseconds(200);
    clientOpts.attempts        = 2;

    UpdaterOptions updaterOpts;
    updaterOpts.bForceErase  = fdp.ConsumeBool();
    updaterOpts.pollInterval = std::chrono::milliseconds(1);
    updaterOpts.eraseTimeout = std::chrono::milliseconds(2000);

    try
    {
        SimTransport           simTransport(device);
        FaultyTransport        faultyTransport(simTransport);
        ScriptedFaultTransport scripted(faultyTransport, device, plan);
        BootloaderClient       client(scripted, clientOpts);
        Updater                updater(client, updaterOpts);

        const auto firstRes = updater.run(pkgs.v2);
        device.run(50U);
        if (device.flash().violations() != 0)
        {
            std::abort();
        }
        verifyProtectedFlashUnchanged(device.flash(), snap);
        if (firstRes.ok())
        {
            if ((device.mode() == SimDevice::Mode::App) &&
                (device.appVersion() != kV2Version))
            {
                std::abort();
            }
            verifyDeviceHoldsExactPackage(device, *pLayout, pkgs.v2);
        }

        // Clean retry must always succeed.
        if (device.mode() != SimDevice::Mode::Bootloader)
        {
            device.resetWithButton();
        }
        SimTransport  cleanTransport(device);
        ClientOptions cleanClientOpts;
        cleanClientOpts.responseTimeout = std::chrono::milliseconds(50);
        cleanClientOpts.finishTimeout   = std::chrono::milliseconds(500);
        cleanClientOpts.attempts        = 3;
        BootloaderClient cleanClient(cleanTransport, cleanClientOpts);
        UpdaterOptions   cleanUpdaterOpts;
        cleanUpdaterOpts.pollInterval = std::chrono::milliseconds(1);
        cleanUpdaterOpts.eraseTimeout = std::chrono::milliseconds(5000);
        Updater cleanUpdater(cleanClient, cleanUpdaterOpts);

        const auto retryRes = cleanUpdater.run(pkgs.v2);
        if (!retryRes.ok())
        {
            std::abort();
        }
        device.run(600U);
        if ((device.flash().violations() != 0) ||
            (device.mode() != SimDevice::Mode::App) ||
            (device.appVersion() != kV2Version))
        {
            std::abort();
        }
        verifyProtectedFlashUnchanged(device.flash(), snap);
        verifyDeviceHoldsExactPackage(device, *pLayout, pkgs.v2);
    }
    catch (const std::out_of_range &)
    {
        std::abort();
    }

    return 0;
}
