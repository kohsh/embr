/**
 * @file SimHelpers.h
 * @brief Packages and update runs for the simulator tests.
 */
#pragma once

/* ==== Application Includes ================================================ */
#include <embr/boot/sim/SimDevice.h>

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/boot/update/Updater.h>
#include <embr/reference/blackpill/board.h>

/* ==== Standard Library Includes =========================================== */
#include <optional>

namespace embr::boot::test
{

// The simulated device is embr::boot_sim's; the tests name it as their own.
using namespace embr::boot::sim;

namespace fu = embr::boot;

using embr::boot::sim::makeAppBody;

/** @brief makeAppBody() for the Black Pill's slot, the tests' board. */
inline std::vector<uint8_t>
makeAppBody(
    size_t  size,
    AppKind kind,
    uint8_t salt = 0
)
{
    return embr::boot::sim::makeAppBody(
        size, kind, salt, EMBR_REF_APP_LOAD_ADDRESS, EMBR_REF_RAM_START
    );
}

/** @brief Test key slot 0 (seed 0x11 ...) and an unknown key (seed 0x77 ...). */
inline fu::SigningKey
testKey(
    uint8_t seedByte = 0x11
)
{
    std::array<uint8_t, 32> seed{};
    for (size_t i = 0; i < seed.size(); ++i)
    {
        seed[i] = static_cast<uint8_t>(seedByte + i);
    }
    return fu::SigningKey::fromSeed(seed);
}

/** @brief A device holding testKey() in slot 0 (key id 0). */
inline SimDevice::Options
deviceOptions(
    uint32_t                seed    = 1,
    const embrBootLayout_t *pLayout = nullptr
)
{
    SimDevice::Options options;
    options.seed = seed;
    options.pLayout =
        (pLayout != nullptr) ? pLayout : embrRefBlackPillBoardLayout();
    options.boardId = EMBR_REF_BOARD_ID;
    options.keys.emplace_back(0, testKey().publicKey);
    return options;
}

/** @brief A model-app package for @p pLayout (default: the Black Pill). */
inline fu::Package
makePackage(
    AppKind                              kind,
    uint32_t                             version,
    const std::optional<fu::SigningKey> &key      = testKey(),
    size_t                               bodySize = 2048,
    uint8_t                              salt     = 0,
    uint8_t                              keyId    = 0,
    const embrBootLayout_t              *pLayout  = nullptr
)
{
    const embrBootLayout_t *pResolved =
        (pLayout != nullptr) ? pLayout : embrRefBlackPillBoardLayout();
    fu::PackageInfo info;
    info.boardId     = EMBR_REF_BOARD_ID;
    info.loadAddress = pResolved->slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
    info.version     = version;
    return fu::PackageBuilder::build(
        makeAppBody(
            bodySize, kind, salt, info.loadAddress, pResolved->ramStart
        ),
        info, key, keyId
    );
}

/** @brief Puts the device in update mode, the way a host would. */
inline void
enterBootloader(
    SimDevice &device
)
{
    if (device.mode() == SimDevice::Mode::Bootloader)
    {
        return;
    }
    if (!device.requestBootloader())
    {
        device.resetWithButton();
    }
}

/** @brief Runs the Updater against @p device (already in update mode). */
inline fu::UpdateResult
runUpdate(
    SimDevice         &device,
    const fu::Package &package,
    fu::UpdaterOptions options = {}
)
{
    SimTransport         transport(device);
    fu::BootloaderClient client(transport);
    fu::Updater          updater(client, options);
    return updater.run(package);
}

} // namespace embr::boot::test
