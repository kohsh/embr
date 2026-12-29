/**
 * @file PowerCutTest.cpp
 * @brief X-*: power cuts and resets at every flash operation of an update (and of the
 *        first boot after it), one or several, never run a broken image, and running the
 *        update again always converges (plan invariants I-1 to I-6),
 *        parameterized across STM32F4, STM32G4 (strict ECC), and QSPI
 *        (256 B page + separate state sector) flash geometries.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/image/crc32.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

using namespace embr::boot::test;

namespace
{

constexpr uint32_t kV1 = 0x01000000;
constexpr uint32_t kV2 = 0x02000000;

struct FlashGeometry
{
    const char             *name;
    const embrBootLayout_t *pLayout;
    size_t                  smallBodySize;
};

template <size_t N>
constexpr std::array<embrBootSector_t, N>
makeSectors
(
    uint32_t baseAddress,
    uint32_t sectorSize
)
{
    std::array<embrBootSector_t, N> sectors{};
    for (uint32_t i = 0; i < N; ++i)
    {
        sectors[i] = {
            .index   = i,
            .address = baseAddress + (i * sectorSize),
            .size    = sectorSize,
        };
    }
    return sectors;
}

// Geometry 2: STM32G4 strict ECC (2 KB pages, 8-byte double-word granule, inline state).
constexpr std::array<embrBootSector_t, 256> kG4Sectors =
    makeSectors<256>(0x08000000U, 2048U);

const embrBootLayout_t kG4Layout = {
    .pSectors            = kG4Sectors.data(),
    .sectorCount         = static_cast<uint32_t>(kG4Sectors.size()),
    .slotFirstSector     = 24U,
    .slotAddress         = 0x0800C000UL,
    .slotSize            = 232UL * 2048UL,
    .stateAddress        = 0x0800C000UL + EMBR_BOOT_SLOT_OFF_STATE,
    .stateSectorIndex    = UINT32_MAX,
    .programGranuleBytes = 8U,
    .stateWordStride     = 8U,
    .bStrictEcc          = true,
    .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
    .ramStart            = EMBR_REF_RAM_START,
    .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
};

// Geometry 3: RP2350 / ESP32 QSPI (4 KB sectors, 256-byte page, dedicated state sector).
constexpr std::array<embrBootSector_t, 128> kQspiSectors =
    makeSectors<128>(0x10000000U, 4096U);

const embrBootLayout_t kQspiLayout = {
    .pSectors            = kQspiSectors.data(),
    .sectorCount         = static_cast<uint32_t>(kQspiSectors.size()),
    .slotFirstSector     = 17U,
    .slotAddress         = 0x10011000UL,
    .slotSize            = 111UL * 4096UL,
    .stateAddress        = 0x10010000UL,
    .stateSectorIndex    = 16U,
    .programGranuleBytes = 256U,
    .stateWordStride     = 256U,
    .bStrictEcc          = false,
    .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
    .ramStart            = EMBR_REF_RAM_START,
    .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
};

// Geometry 4: ESP32 SPI flash (as 3, but the state words 4 bytes apart: each is
// programmed with its own 4 bytes, the body in 256-byte pages).
const embrBootLayout_t kEspLayout = []() noexcept
{
    embrBootLayout_t layout = kQspiLayout;
    layout.stateWordStride  = 4U;
    return layout;
}();

struct Scenario
{
    fu::Package        v1;
    fu::Package        v2;
    SimDevice::Options options;
    uint32_t           bodyAddress;
};

/** @brief Old app installed and confirmed, now running; the update starts. */
void
begin
(
    SimDevice      &device,
    const Scenario &scenario
)
{
    device.install(scenario.v1.bytes());
    device.powerOn();
    device.run(1000);
    enterBootloader(device);
}

/** @brief Ops in a clean update plus the first boot and confirm. */
uint64_t
cleanRunOps
(
    const Scenario &scenario
)
{
    SimDevice device(scenario.options);
    begin(device, scenario);
    const uint64_t start = device.flash().ops();
    EXPECT_TRUE(runUpdate(device, scenario.v2).ok());
    device.run(1000);
    EXPECT_EQ(device.appVersion(), kV2);
    return device.flash().ops() - start;
}

/** @brief Whatever runs after power returns is a complete, checked image. */
void
expectSafe
(
    SimDevice      &device,
    const Scenario &scenario,
    uint64_t        cut
)
{
    if (device.mode() != SimDevice::Mode::App)
    {
        return;
    }
    const auto &expected =
        device.appVersion() == kV1 ? scenario.v1 : scenario.v2;
    ASSERT_TRUE(device.appVersion() == kV1 || device.appVersion() == kV2)
        << "cut " << cut;
    std::vector<uint8_t> body(expected.body().size());
    device.flash().read(scenario.bodyAddress, body.data(), body.size());
    ASSERT_TRUE(std::equal(body.begin(), body.end(), expected.body().begin()))
        << "cut " << cut << ": the app started from a body that isn't whole";
}

/**
 * @brief Cut at op @p cut, power on, check, then update again until v2 runs.
 * @return True if the cut happened (the run reached op @p cut).
 */
bool
cutAndRecover
(
    const Scenario &scenario,
    uint64_t        cut,
    uint32_t        seed
)
{
    auto options = scenario.options;
    options.seed = seed;
    SimDevice device(options);
    begin(device, scenario);
    device.flash().armCut(device.flash().ops() + cut);

    (void)runUpdate(device, scenario.v2);
    device.run(1000);
    const bool bCut = device.flash().dead();

    device.powerOn();
    device.run(200);
    expectSafe(device, scenario, cut);
    if (::testing::Test::HasFatalFailure())
    {
        return bCut;
    }

    // The update converges: run it again (it may resume) unless v2 already runs.
    for (int attempt = 0;
         attempt < 2 &&
         (device.mode() != SimDevice::Mode::App || device.appVersion() != kV2);
         ++attempt)
    {
        device.run(1000);
        if (device.mode() == SimDevice::Mode::App && device.appVersion() == kV2)
        {
            break;
        }
        enterBootloader(device);
        const auto result = runUpdate(device, scenario.v2);
        EXPECT_TRUE(result.ok())
            << "cut " << cut << " (" << (bCut ? "cut" : "no cut")
            << "): " << result.message;
        if (!result.ok())
        {
            return bCut;
        }
    }
    device.run(1000);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App) << "cut " << cut;
    EXPECT_EQ(device.appVersion(), kV2) << "cut " << cut;
    EXPECT_EQ(device.flash().violations(), 0) << "cut " << cut;
    return bCut;
}

void
sweep
(
    const Scenario &scenario,
    uint32_t        seed,
    uint64_t        stride = 1
)
{
    const uint64_t ops = cleanRunOps(scenario);
    ASSERT_GT(ops, 100U);
    uint64_t runs = 0;
    uint64_t cuts = 0;
    for (uint64_t cut = 0; cut <= ops; cut += stride)
    {
        ++runs;
        cuts += cutAndRecover(scenario, cut, seed + static_cast<uint32_t>(cut))
                    ? 1U
                    : 0U;
        if (::testing::Test::HasFailure())
        {
            return;
        }
    }
    // Every op of the clean run was cut at; only the one past the end isn't.
    EXPECT_GE(cuts + 1, runs) << ops << " ops";
}

/** @brief One interruption of what the device writes. */
struct Cut
{
    uint64_t op        = 0U; /**< After so many operations of this attempt. */
    bool     bKeepsRam = false; /**< A reset, not the power. */
    bool bStartsOld = false; /**< The attempt goes back to the first version. */
    uint32_t sleeps =
        0U; /**< So often the app that runs then is off for a while. */
};

/** @brief From the first version to the second, both small. */
Scenario
smallUpdate
(
    const FlashGeometry &geom
)
{
    return {
        .v1 = makePackage(
            AppKind::Good, kV1, testKey(), geom.smallBodySize, 0, 0,
            geom.pLayout
        ),
        .v2 = makePackage(
            AppKind::Good, kV2, testKey(), geom.smallBodySize, 5, 0,
            geom.pLayout
        ),
        .options     = deviceOptions(1, geom.pLayout),
        .bodyAddress = geom.pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY,
    };
}

/** @brief An attempt for each of @p cuts, all interrupted, and then one in peace. */
void
cutsAndRecovery
(
    const Scenario         &scenario,
    const std::vector<Cut> &cuts,
    uint32_t                seed
)
{
    auto options            = scenario.options;
    options.seed            = seed;
    options.bWakeHeaderOnly = (seed % 2U) == 0U;
    SimDevice device(options);
    begin(device, scenario);
    for (const Cut &cut : cuts)
    {
        enterBootloader(device);
        device.flash().armCut(device.flash().ops() + cut.op);
        (void)runUpdate(device, cut.bStartsOld ? scenario.v1 : scenario.v2);
        device.run(1000);
        if (cut.bKeepsRam)
        {
            device.resetAfterCut(EMBR_BOOT_RESET_WATCHDOG);
        }
        else
        {
            device.powerOn();
        }
        device.run(200);
        expectSafe(device, scenario, cut.op);
        const auto before = device.mode();
        for (uint32_t i = 0U; i < cut.sleeps; ++i)
        {
            device.sleepAndWake();
            device.run(20U);
            expectSafe(device, scenario, cut.op);
        }
        if (::testing::Test::HasFatalFailure())
        {
            return;
        }
        ASSERT_EQ(device.mode(), before) << "seed " << seed << ": it slept";
    }
    enterBootloader(device);
    const auto result = runUpdate(device, scenario.v2);
    ASSERT_TRUE(result.ok()) << "seed " << seed << ": " << result.message;
    device.run(1000);
    ASSERT_EQ(device.mode(), SimDevice::Mode::App) << "seed " << seed;
    ASSERT_EQ(device.appVersion(), kV2) << "seed " << seed;
    ASSERT_EQ(device.flash().violations(), 0) << "seed " << seed;
}

class PowerCut : public ::testing::TestWithParam<FlashGeometry>
{
};

} // namespace

TEST_P(
    PowerCut,
    X01_SignedUpdateEveryOperation
)
{
    const auto &geom = GetParam();
    sweep(
        {
            .v1 = makePackage(
                AppKind::Good, kV1, testKey(), geom.smallBodySize, 0, 0,
                geom.pLayout
            ),
            .v2 = makePackage(
                AppKind::Good, kV2, testKey(), geom.smallBodySize, 5, 0,
                geom.pLayout
            ),
            .options     = deviceOptions(1, geom.pLayout),
            .bodyAddress = geom.pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY,
        },
        100
    );
}

TEST_P(
    PowerCut,
    X02_SignedUpdateEveryOperationOtherNoise
)
{
    const auto &geom = GetParam();
    sweep(
        {
            .v1 = makePackage(
                AppKind::Good, kV1, testKey(), geom.smallBodySize, 0, 0,
                geom.pLayout
            ),
            .v2 = makePackage(
                AppKind::Good, kV2, testKey(), geom.smallBodySize, 5, 0,
                geom.pLayout
            ),
            .options     = deviceOptions(1, geom.pLayout),
            .bodyAddress = geom.pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY,
        },
        9000
    );
}

TEST_P(
    PowerCut,
    X03_UnsignedUpdateWithConsentEveryOperation
)
{
    const auto &geom            = GetParam();
    auto        options         = deviceOptions(1, geom.pLayout);
    options.consentPressAfterMs = 50;
    sweep(
        {
            .v1 = makePackage(
                AppKind::Good, kV1, testKey(), geom.smallBodySize, 0, 0,
                geom.pLayout
            ),
            .v2 = makePackage(
                AppKind::Good, kV2, std::nullopt, geom.smallBodySize, 5, 0,
                geom.pLayout
            ),
            .options     = options,
            .bodyAddress = geom.pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY,
        },
        300
    );
}

TEST_P(
    PowerCut,
    X04_MultiSectorUpdateSampled
)
{
    const auto    &geom = GetParam();
    const Scenario scenario{
        .v1 = makePackage(
            AppKind::Good, kV1, testKey(), size_t{200} * 1024, 0, 0,
            geom.pLayout
        ),
        .v2 = makePackage(
            AppKind::Good, kV2, testKey(), (size_t{70} * 1024) + 4U, 5, 0,
            geom.pLayout
        ),
        .options     = deviceOptions(1, geom.pLayout),
        .bodyAddress = geom.pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY,
    };
    for (uint64_t cut = 0; cut < 12; ++cut)
    {
        cutAndRecover(scenario, cut, 500 + static_cast<uint32_t>(cut));
    }
    sweep(scenario, 700, 97);
}

/* The first operations of an update zero the installed app's magic. Cut there,
 * the slot still says its upload is open, and going back to the version that
 * was installed resumes it, over a magic with some of its bits cleared. */
TEST_P(
    PowerCut,
    X14_GoingBackAfterACutInTheFirstOperations
)
{
    const auto &geom = GetParam();
    const auto  v1   = makePackage(
        AppKind::Good, kV1, testKey(), geom.smallBodySize, 0, 0, geom.pLayout
    );
    const auto v2 = makePackage(
        AppKind::Good, kV2, testKey(), geom.smallBodySize, 5, 0, geom.pLayout
    );
    for (uint32_t run = 0; run < 40; ++run)
    {
        SimDevice device(deviceOptions(run + 1U, geom.pLayout));
        device.powerOn();
        ASSERT_TRUE(runUpdate(device, v1).ok());
        device.run(1000);
        enterBootloader(device);
        device.flash().armCut(device.flash().ops() + (run % 4U));
        (void)runUpdate(device, v2);

        device.powerOn();
        device.run(1000);
        enterBootloader(device);
        const auto result = runUpdate(device, v1);
        ASSERT_TRUE(result.ok()) << "run " << run << ": " << result.message;
        device.run(1000);
        ASSERT_EQ(device.mode(), SimDevice::Mode::App) << "run " << run;
        ASSERT_EQ(device.appVersion(), kV1) << "run " << run;
        ASSERT_EQ(device.flash().violations(), 0) << "run " << run;
    }
}

/** For the bug where an app that couldn't write its confirmation gets a fourth trial. */
TEST_P(
    PowerCut,
    X05_CutWhileTheAppConfirms
)
{
    const Scenario scenario  = smallUpdate(GetParam());
    uint32_t       confirmed = 0U;
    for (uint32_t run = 0U; run < 300U; ++run)
    {
        auto options = scenario.options;
        options.seed = 4000U + run;
        SimDevice device(options);
        begin(device, scenario);
        ASSERT_TRUE(runUpdate(device, scenario.v2).ok());
        for (int ms = 0; ms < 100 && device.mode() != SimDevice::Mode::App;
             ++ms)
        {
            device.run(1); // It restarts, and the app hasn't done anything yet
        }
        ASSERT_EQ(device.mode(), SimDevice::Mode::App) << "run " << run;
        ASSERT_FALSE(device.lastBoot().bAppConfirmed) << "it is on trial";

        // The next thing written is the confirmation: cut it, for as long as there is one.
        bool bCut = true;
        for (int boot = 0; bCut && boot < 5; ++boot)
        {
            device.flash().armCut(device.flash().ops());
            device.run(1000);
            bCut = device.flash().dead();
            ASSERT_TRUE(bCut || boot != 0) << "it hasn't confirmed itself";
            device.powerOn();
            ASSERT_LE(device.lastBoot().trialsUsed, EMBR_BOOT_SLOT_TRIALS)
                << "run " << run;
            if (device.mode() == SimDevice::Mode::Bootloader)
            {
                ASSERT_EQ(
                    device.lastBoot().reason, EMBR_BOOT_REASON_FAILED_TRIALS
                ) << "run "
                  << run;
                break;
            }
            ASSERT_EQ(device.appVersion(), kV2) << "run " << run;
        }
        // Left in peace, it is the one or the other, and stays so.
        const auto mode = device.mode();
        for (int boot = 0; boot < 5; ++boot)
        {
            device.run(1000);
            device.powerOn();
            ASSERT_EQ(device.mode(), mode) << "run " << run;
        }
        confirmed += device.lastBoot().bAppConfirmed ? 1U : 0U;
        ASSERT_EQ(device.flash().violations(), 0) << "run " << run;
    }
    EXPECT_GT(confirmed, 250U) << "a torn confirmation counts as one";
}

TEST_P(
    PowerCut,
    X06_TwoCutsInARow
)
{
    const Scenario scenario = smallUpdate(GetParam());
    const uint64_t ops      = cleanRunOps(scenario);
    std::mt19937   rng(static_cast<uint32_t>(ops)); // The same each time
    for (uint64_t first = 0U; first <= ops; ++first)
    {
        // The second one anywhere in the retry, often right at its start.
        const uint64_t second = rng() % (((first % 3U) == 0U) ? 8U : ops);
        cutsAndRecovery(
            scenario, {{.op = first}, {.op = second}},
            6000U + static_cast<uint32_t>(first)
        );
        if (::testing::Test::HasFailure())
        {
            return;
        }
    }
}

/** 10,000 sequences in all; `EMBR_BOOT_CUT_SEQUENCES` for more, for each kind of flash. */
TEST_P(
    PowerCut,
    X07_RandomSequencesOfCutsAndResets
)
{
    const Scenario    scenario = smallUpdate(GetParam());
    const uint64_t    ops      = cleanRunOps(scenario);
    const char *const pWanted  = std::getenv("EMBR_BOOT_CUT_SEQUENCES");
    const char *const pSeed    = std::getenv("EMBR_BOOT_CUT_SEED");
    const uint64_t    sequences =
        pWanted != nullptr ? std::strtoull(pWanted, nullptr, 10) : 3400U;
    const auto first = static_cast<uint32_t>(
        pSeed != nullptr ? std::strtoull(pSeed, nullptr, 10) : 1U
    );
    for (uint64_t i = 0U; i < sequences; ++i)
    {
        const uint32_t   seed = first + static_cast<uint32_t>(i);
        std::mt19937     rng(seed);
        std::vector<Cut> cuts(1U + (rng() % 5U));
        for (Cut &cut : cuts)
        {
            cut.op         = rng() % (((rng() % 2U) == 0U) ? 12U : ops + 1U);
            cut.bKeepsRam  = (rng() % 3U) == 0U;
            cut.bStartsOld = (rng() % 4U) == 0U;
            cut.sleeps     = rng() % 6U;
        }
        cutsAndRecovery(scenario, cuts, seed);
        if (::testing::Test::HasFailure())
        {
            ADD_FAILURE()
                << "again with EMBR_BOOT_CUT_SEQUENCES=1 EMBR_BOOT_CUT_SEED="
                << seed;
            return;
        }
    }
}

TEST_P(
    PowerCut,
    X08_AResetAtEveryOperationKeepsTheRam
)
{
    const Scenario scenario = smallUpdate(GetParam());
    const uint64_t ops      = cleanRunOps(scenario);
    for (uint64_t cut = 0U; cut <= ops; ++cut)
    {
        cutsAndRecovery(
            scenario, {{.op = cut, .bKeepsRam = true}},
            8000U + static_cast<uint32_t>(cut)
        );
        if (::testing::Test::HasFailure())
        {
            return;
        }
    }
}

/** Bits that a cut left between 0 and 1 read differently at each boot. */
TEST_P(
    PowerCut,
    X09_UnstableBitsNeverChangeADecisionForTheWorse
)
{
    const Scenario scenario = smallUpdate(GetParam());
    const uint64_t ops      = cleanRunOps(scenario);
    size_t         unstable = 0U;
    for (uint64_t cut = 0U; cut <= ops; cut += 3U)
    {
        auto options = scenario.options;
        options.seed = 9500U + static_cast<uint32_t>(cut);
        SimDevice device(options);
        begin(device, scenario);
        device.flash().armCut(device.flash().ops() + cut);
        (void)runUpdate(device, scenario.v2);
        device.run(1000);
        device.powerOn();
        unstable += device.flash().weakWords() != 0U ? 1U : 0U;
        for (int boot = 0; boot < 20; ++boot)
        {
            expectSafe(device, scenario, cut);
            if (::testing::Test::HasFatalFailure())
            {
                return;
            }
            device.powerOn();
        }
        EXPECT_EQ(device.flash().violations(), 0) << "cut " << cut;
    }
    EXPECT_GT(unstable, 0U) << "no cut left an unstable bit";
}

/** A flash that refuses, fails or lies, once, at any point: the host hears of it or it doesn't matter. */
TEST_P(
    PowerCut,
    X15_AFaultyFlashNeverRunsABrokenImage
)
{
    const Scenario scenario = smallUpdate(GetParam());
    const uint64_t ops      = cleanRunOps(scenario);
    uint32_t       noticed  = 0U;
    for (const auto fault : {
             FakeFlash::Fault::Refuses,
             FakeFlash::Fault::Lies,
             FakeFlash::Fault::Fails,
         })
    {
        for (uint64_t op = 0U; op <= ops; ++op)
        {
            auto options = scenario.options;
            options.seed = 15000U + static_cast<uint32_t>(op);
            SimDevice device(options);
            begin(device, scenario);
            device.flash().armFault(device.flash().ops() + op, fault);
            noticed += runUpdate(device, scenario.v2).ok() ? 0U : 1U;
            device.run(1000);
            for (int boot = 0; boot < 3; ++boot)
            {
                expectSafe(device, scenario, op);
                if (::testing::Test::HasFatalFailure())
                {
                    return;
                }
                device.powerOn();
                device.run(200);
            }
            // The next one doesn't go wrong.
            enterBootloader(device);
            const auto result = runUpdate(device, scenario.v2);
            ASSERT_TRUE(result.ok())
                << "fault at " << op << ": " << result.message;
            device.run(1000);
            ASSERT_EQ(device.mode(), SimDevice::Mode::App) << "fault at " << op;
            ASSERT_EQ(device.appVersion(), kV2) << "fault at " << op;
        }
    }
    EXPECT_GT(noticed, ops / 8U) << "the faults hit nothing that is checked";
}

INSTANTIATE_TEST_SUITE_P(
    FlashGeometries,
    PowerCut,
    ::testing::Values(
        FlashGeometry{
            .name          = "Stm32f4_4B",
            .pLayout       = embrRefBlackPillBoardLayout(),
            .smallBodySize = 2052U,
        },
        FlashGeometry{
            .name          = "Stm32g4_8B_StrictEcc",
            .pLayout       = &kG4Layout,
            .smallBodySize = 2052U,
        },
        FlashGeometry{
            .name          = "Qspi_256B_SeparateState",
            .pLayout       = &kQspiLayout,
            .smallBodySize = 28676U,
        },
        FlashGeometry{
            .name          = "Esp_256B_Stride4_SeparateState",
            .pLayout       = &kEspLayout,
            .smallBodySize = 28676U,
        }
    ),
    [](const ::testing::TestParamInfo<FlashGeometry> &paramInfo)
    { return paramInfo.param.name; }
);

/**
 * Two builds on one ESP32-style chip, one programming 4 bytes at once and the
 * other a 256-byte page (both with 4-byte state words): an update the one cut
 * at any point is read and resumed by the other just as by itself, and
 * finished, both ways round.
 */
TEST(
    PowerCutMixedGranule,
    X16_AnUpdateCutUnderOneGranuleIsResumedUnderTheOther
)
{
    for (const auto &[from, to] : {
             std::pair<uint16_t, uint16_t>{4U, 256U},
             std::pair<uint16_t, uint16_t>{256U, 4U},
         })
    {
        embrBootLayout_t layout    = kEspLayout;
        layout.programGranuleBytes = from;
        const FlashGeometry geom{
            .name          = "Mixed",
            .pLayout       = &layout,
            .smallBodySize = 28676U,
        };
        const Scenario scenario = smallUpdate(geom);
        const uint64_t ops      = cleanRunOps(scenario);
        ASSERT_GT(ops, 100U);

        // Cut under `from`, then run the update under @p after until v2 runs;
        // whether its first try resumed.
        const auto cutThenFinish = [&](uint64_t cut, uint16_t after)
        {
            const std::string where    = std::to_string(from) + " -> " +
                                         std::to_string(after) + ", cut " +
                                         std::to_string(cut);
            layout.programGranuleBytes = from;
            auto options               = scenario.options;
            options.seed               = 100U + static_cast<uint32_t>(cut);
            SimDevice device(options);
            begin(device, scenario);
            device.flash().armCut(device.flash().ops() + cut);
            (void)runUpdate(device, scenario.v2);
            device.run(1000);

            layout.programGranuleBytes = after; // The other build starts.
            device.powerOn();
            device.run(200);
            expectSafe(device, scenario, cut);
            std::optional<bool> bResumed;
            for (int attempt = 0;
                 attempt < 2 && !::testing::Test::HasFatalFailure() &&
                 (device.mode() != SimDevice::Mode::App ||
                  device.appVersion() != kV2);
                 ++attempt)
            {
                enterBootloader(device);
                const auto result = runUpdate(device, scenario.v2);
                EXPECT_TRUE(result.ok()) << where << ": " << result.message;
                if (!bResumed.has_value())
                {
                    bResumed = result.bResumed;
                }
                device.run(1000);
            }
            EXPECT_EQ(device.mode(), SimDevice::Mode::App) << where;
            EXPECT_EQ(device.appVersion(), kV2) << where;
            EXPECT_EQ(device.flash().violations(), 0) << where;
            return bResumed;
        };

        const uint64_t step    = std::max<uint64_t>(1U, ops / 40U);
        uint32_t       resumes = 0U;
        for (uint64_t cut = 0; cut <= ops; cut += step)
        {
            const auto bSame  = cutThenFinish(cut, from);
            const auto bOther = cutThenFinish(cut, to);
            ASSERT_FALSE(::testing::Test::HasFailure());
            EXPECT_EQ(bOther, bSame) << from << " -> " << to << ", cut " << cut
                                     << ": resumed (or not) otherwise";
            resumes += (bSame == std::optional<bool>{true}) ? 1U : 0U;
        }
        EXPECT_GT(resumes, 5U) << "the cuts hit no upload to resume";
    }
}

TEST(
    FakeFlashStrictEcc,
    DetectsAndRejectsDoubleWordOverwrite
)
{
    FakeFlash                    flash(kG4Layout, 42U);
    const std::array<uint8_t, 8> first  = {1, 2, 3, 4, 0xFF, 0xFF, 0xFF, 0xFF};
    const std::array<uint8_t, 8> second = {1, 2, 3, 4, 5, 6, 7, 8};

    EXPECT_TRUE(
        flash.program(kG4Layout.slotAddress, first.data(), first.size())
    );
    EXPECT_EQ(flash.violations(), 0);

    // Re-programming any byte in the same 8-byte ECC line must fail and count.
    EXPECT_FALSE(
        flash.program(kG4Layout.slotAddress, second.data(), second.size())
    );
    EXPECT_EQ(flash.violations(), 1);
}

/** What each kind of processor starts, and what it refuses to. */
TEST(
    BootDecisionByArchitecture,
    TheImageHasToFitTheProcessor
)
{
    struct Case
    {
        embrBootArch_t arch;
        uint8_t        firstByte;
        bool           bStarts;
    };
    for (const Case &one : {
             Case{
                 .arch      = EMBR_BOOT_ARCH_RISCV,
                 .firstByte = 0x6FU,
                 .bStarts   = true,
             },
             Case{
                 .arch      = EMBR_BOOT_ARCH_XTENSA,
                 .firstByte = 0xE9U,
                 .bStarts   = true,
             },
             Case{
                 .arch      = EMBR_BOOT_ARCH_XTENSA,
                 .firstByte = 0xE8U,
                 .bStarts   = false,
             },
             // The stack isn't aligned
             Case{
                 .arch      = EMBR_BOOT_ARCH_ARM_CORTEX_M,
                 .firstByte = 0x01U,
                 .bStarts   = false,
             },
         })
    {
        embrBootLayout_t layout = kQspiLayout;
        layout.arch             = one.arch;
        fu::PackageInfo info;
        info.boardId     = EMBR_REF_BOARD_ID;
        info.loadAddress = layout.slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
        info.version     = kV1;
        auto body        = makeAppBody(
            4096U, AppKind::Good, 0, info.loadAddress, layout.ramStart
        );
        body[0] = one.firstByte;
        SimDevice device(deviceOptions(1, &layout));
        device.install(
            fu::PackageBuilder::build(body, info, testKey(), 0).bytes()
        );
        device.powerOn();
        EXPECT_EQ(device.mode() == SimDevice::Mode::App, one.bStarts)
            << "arch " << static_cast<int>(one.arch) << ", first byte "
            << int{one.firstByte};
    }
}
