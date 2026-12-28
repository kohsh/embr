/**
 * @file BootDecisionTest.cpp
 * @brief B-*: the boot decision on the simulated device: no app, corrupt
 *        images, requests, the button, trials, crash loops and torn words.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/contract/slot_layout.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>
#include <string_view>
#include <vector>

using namespace embr::boot::test;

namespace
{

/** @brief A device with @p package installed (as if by a finished update). */
SimDevice &
installed
(
    SimDevice         &device,
    const fu::Package &package,
    bool               bConfirmed = true
)
{
    device.install(package.bytes(), bConfirmed);
    device.powerOn();
    return device;
}

} // namespace

TEST(
    BootDecision,
    B01_BlankFlashStaysInUpdateMode
)
{
    SimDevice device(deviceOptions());
    device.powerOn();
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_NO_APP);
    device.run(60000);
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader)
        << "no idle timeout without an app";
}

TEST(
    BootDecision,
    B02_ConfirmedAppStarts
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Good, 0x01000000));
    ASSERT_EQ(device.mode(), SimDevice::Mode::App);
    EXPECT_EQ(device.appVersion(), 0x01000000U);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_NONE);
}

TEST(
    BootDecision,
    B03_CorruptBodyIsNotStarted
)
{
    SimDevice  device(deviceOptions());
    const auto package = makePackage(AppKind::Good, 1);
    device.install(package.bytes());
    device.flash().poke(EMBR_REF_APP_LOAD_ADDRESS + 0x300, {0x00});
    device.powerOn();
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_CORRUPT);
}

TEST(
    BootDecision,
    B04_BadVectorsAreNotStarted
)
{
    SimDevice       device(deviceOptions());
    fu::PackageInfo info;
    info.boardId     = EMBR_REF_BOARD_ID;
    info.loadAddress = EMBR_REF_APP_LOAD_ADDRESS;
    auto body        = makeAppBody(1024, AppKind::Good);
    body[3]          = 0x30; // SP 0x30018000: outside RAM
    device.install(fu::PackageBuilder::build(body, info, testKey()).bytes());
    device.powerOn();
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_CORRUPT);
}

TEST(
    BootDecision,
    B05_RequestEntersAndIdleTimeoutReturnsToApp
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Good, 1));
    device.run(1000);
    ASSERT_TRUE(device.requestBootloader());
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_REQUESTED);
    device.run(device.config().idleTimeoutMs - 10);
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    device.run(20);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App)
        << "a confirmed app comes back after the idle timeout";
}

TEST(
    BootDecision,
    B06_ButtonEntersUpdateMode
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::NoUsb, 1));
    device.run(1000);
    EXPECT_FALSE(device.requestBootloader()) << "the no-USB app can't be asked";
    device.resetWithButton();
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_BUTTON);
}

TEST(
    BootDecision,
    B07_NewAppGetsThreeTrialsThenStops
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Hang, 1), false);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
    device.run(10000);
    EXPECT_EQ(device.appStarts(), 3);
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_FAILED_TRIALS);
}

TEST(
    BootDecision,
    B08_CrashingNewAppIsReported
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Crash, 1), false);
    device.run(5000);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_FAILED_TRIALS);

    SimTransport         transport(device);
    fu::BootloaderClient client(transport);
    const auto           info = client.getInfo();
    ASSERT_TRUE(info.ok());
    EXPECT_EQ(info.value.lastFault, 0x0BADC0DEU);
    EXPECT_EQ(info.value.prefix.entryReason, EMBR_BOOT_REASON_FAILED_TRIALS);
}

TEST(
    BootDecision,
    B09_ConfirmedAppCrashLoopStopsAfterFive
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::LateCrash, 1));
    device.run(5000);
    EXPECT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_CRASH_LOOP);
    EXPECT_EQ(device.appStarts(), EMBR_BOOT_MAILBOX_CRASH_LIMIT);
}

TEST(
    BootDecision,
    B10_ConfirmingClearsTrials
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Good, 1), false);
    device.run(1000);
    for (int i = 0; i < 5; ++i)
    {
        device.reset(EMBR_BOOT_RESET_PIN);
        device.run(1000);
        EXPECT_EQ(device.mode(), SimDevice::Mode::App);
    }
    EXPECT_EQ(
        device.flash().peekWord(
            EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_SLOT_OFF_CONFIRMED
        ),
        EMBR_BOOT_SLOT_SET_CONFIRMED
    );
}

TEST(
    BootDecision,
    B11_TornConfirmedCountsAsSetAndIsSolidified
)
{
    SimDevice device(deviceOptions());
    device.install(makePackage(AppKind::Good, 1).bytes(), false);
    std::vector<uint8_t> const torn = {
        0x43,
        0x4F,
        0xFF,
        0xFF,
    }; // "CO" of "CONF": the rest not yet cleared
    device.flash().poke(
        EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_SLOT_OFF_CONFIRMED, torn
    );
    device.powerOn();
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
    EXPECT_TRUE(device.lastBoot().bAppConfirmed);
    EXPECT_EQ(
        device.flash().peekWord(
            EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_SLOT_OFF_CONFIRMED
        ),
        EMBR_BOOT_SLOT_SET_CONFIRMED
    );
    EXPECT_EQ(device.flash().violations(), 0);
}

TEST(
    BootDecision,
    B12_PowerOnResetsTheMailbox
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::LateCrash, 1));
    device.run(250);
    EXPECT_GT(device.mailbox().crashCount, 0U);
    device.powerOn();
    EXPECT_EQ(device.mailbox().crashCount, 0U)
        << "a power cycle starts the crash budget afresh";
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
}

TEST(
    BootDecision,
    B45_WakingUpIsNoNewTrial
)
{
    for (const bool bHeaderOnly : {false, true})
    {
        auto options            = deviceOptions();
        options.bWakeHeaderOnly = bHeaderOnly;
        SimDevice device(options);
        installed(device, makePackage(AppKind::Hang, 1), false);
        const uint64_t ops = device.flash().ops();
        for (int i = 0; i < 10000; ++i)
        {
            device.sleepAndWake();
            ASSERT_EQ(device.mode(), SimDevice::Mode::App) << "sleep " << i;
        }
        EXPECT_EQ(device.lastBoot().trialsUsed, 1);
        EXPECT_EQ(device.flash().ops(), ops) << "it wrote";
        // Each other start is one, whatever it slept meanwhile.
        for (int trial = 2; trial <= 3; ++trial)
        {
            device.reset(EMBR_BOOT_RESET_PIN);
            device.sleepAndWake();
            EXPECT_EQ(device.mode(), SimDevice::Mode::App);
            EXPECT_EQ(device.lastBoot().trialsUsed, trial);
        }
        device.reset(EMBR_BOOT_RESET_PIN);
        EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_FAILED_TRIALS);
    }
}

TEST(
    BootDecision,
    B46_AResetThatCallsItselfAWakeUpUsesATrial
)
{
    SimDevice device(deviceOptions());
    device.install(makePackage(AppKind::Hang, 1).bytes(), false);
    device.reset(EMBR_BOOT_RESET_WAKE); // Nothing has started yet
    EXPECT_EQ(device.lastBoot().trialsUsed, 1);
    device.reset(EMBR_BOOT_RESET_WAKE | EMBR_BOOT_RESET_PIN);
    EXPECT_EQ(device.lastBoot().trialsUsed, 2) << "the other cause counts";
}

TEST(
    BootDecision,
    B47_TheButtonThatWakesItDoesNothingElse
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Good, 1));
    device.setButton(true);
    device.sleepAndWake();
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
    device.reset(EMBR_BOOT_RESET_PIN);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_BUTTON);
}

TEST(
    BootDecision,
    B48_TheBodyIsCheckedUnlessTheMarkVouchesForIt
)
{
    const auto package = makePackage(AppKind::Good, 1);
    for (const bool bHeaderOnly : {false, true})
    {
        auto options            = deviceOptions();
        options.bWakeHeaderOnly = bHeaderOnly;
        SimDevice device(options);
        installed(device, package);
        EXPECT_EQ(device.wakeMark() != 0U, bHeaderOnly);

        const auto checks = [&device](auto &&act)
        {
            const uint64_t before = device.checkedBytes();
            act();
            EXPECT_EQ(device.mode(), SimDevice::Mode::App);
            return device.checkedBytes() != before;
        };
        EXPECT_EQ(checks([&] { device.sleepAndWake(); }), !bHeaderOnly);
        EXPECT_EQ(checks([&] { device.sleepAndWake(); }), !bHeaderOnly)
            << "and again";
        EXPECT_TRUE(checks([&] { device.reset(EMBR_BOOT_RESET_PIN); }));
        EXPECT_TRUE(checks([&] { device.powerOn(); }));
        EXPECT_TRUE(checks(
            [&]
            {
                device.wakeMark() ^= 0x100U;
                device.sleepAndWake();
            }
        )) << "a damaged mark";
        EXPECT_TRUE(checks(
            [&]
            {
                device.wakeMark() = 0U;
                device.sleepAndWake();
            }
        )) << "none";
    }
}

/** For the bug where the mark of the old image vouches for a new one. */
TEST(
    BootDecision,
    B49_UpdateModeTakesTheMarkAway
)
{
    auto options            = deviceOptions();
    options.bWakeHeaderOnly = true;
    SimDevice device(options);
    installed(device, makePackage(AppKind::Good, 1));
    const uint32_t old = device.wakeMark();
    EXPECT_NE(old, 0U);
    device.resetWithButton();
    ASSERT_EQ(device.mode(), SimDevice::Mode::Bootloader);
    EXPECT_EQ(device.wakeMark(), 0U);

    // Even if it were still there: another header, another mark. (A CRC over all of the header
    // is no mark: with the header's own CRC in it, it is the same for each.)
    device.install(makePackage(AppKind::Good, 2).bytes());
    device.flash().poke(EMBR_REF_APP_LOAD_ADDRESS + 0x300, {0x00});
    device.wakeMark() = old;
    device.reset(EMBR_BOOT_RESET_WAKE);
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_CORRUPT);
}

/** The header and the CRC are right: only the vectors say that this is no program. */
TEST(
    BootDecision,
    B50_VectorsThatPointNowhere
)
{
    constexpr uint32_t kBody = EMBR_REF_APP_LOAD_ADDRESS;
    struct Case
    {
        const char *pWhat;
        uint32_t    stack;
        uint32_t    entry;
    };
    constexpr uint32_t kStack = EMBR_REF_RAM_START + 0x8000U;
    const auto boots = [](const std::vector<uint8_t> &body, embrBootArch_t arch)
    {
        embrBootLayout_t layout = *embrRefBlackPillBoardLayout();
        layout.arch             = arch;
        fu::PackageInfo info;
        info.boardId     = EMBR_REF_BOARD_ID;
        info.loadAddress = kBody;
        SimDevice device(deviceOptions(1U, &layout));
        device.install(
            fu::PackageBuilder::build(body, info, testKey(), 0).bytes()
        );
        device.powerOn();
        return device.mode() == SimDevice::Mode::App;
    };
    for (const Case &one : {
             Case{
                 .pWhat = "good",
                 .stack = kStack,
                 .entry = kBody + 0x101U,
             },
             Case{
                 .pWhat = "stack below the RAM",
                 .stack = 0x1000U,
                 .entry = kBody + 0x101U,
             },
             Case{
                 .pWhat = "no Thumb code",
                 .stack = kStack,
                 .entry = kBody + 0x100U,
             },
             Case{
                 .pWhat = "before the body",
                 .stack = kStack,
                 .entry = kBody - 0xFFU,
             },
             Case{
                 .pWhat = "behind the body",
                 .stack = kStack,
                 .entry = kBody + 0x801U,
             },
         })
    {
        auto body = makeAppBody(2048U, AppKind::Good);
        embrBootImageWriteU32(body.data(), one.stack);
        embrBootImageWriteU32(&body[4], one.entry);
        EXPECT_EQ(
            boots(body, EMBR_BOOT_ARCH_ARM_CORTEX_M),
            std::string_view(one.pWhat) == "good"
        ) << one.pWhat;
    }
    EXPECT_FALSE(
        boots(std::vector<uint8_t>(4U, 0xE9U), EMBR_BOOT_ARCH_ARM_CORTEX_M)
    );
    EXPECT_FALSE(
        boots(std::vector<uint8_t>(20U, 0xE9U), EMBR_BOOT_ARCH_XTENSA)
    );
}

TEST(
    BootDecision,
    B51_ADamagedHeaderIsNotStarted
)
{
    SimDevice device(deviceOptions());
    device.install(makePackage(AppKind::Good, 0x01000000U).bytes());
    device.flash().poke(
        EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_IMAGE_OFF_VERSION + 3U, {0x00U}
    );
    device.powerOn();
    EXPECT_EQ(device.lastBoot().reason, EMBR_BOOT_REASON_CORRUPT);
}

TEST(
    BootDecision,
    B52_ABriefPressIsNoRequest
)
{
    SimDevice device(deviceOptions());
    installed(device, makePackage(AppKind::Good, 1U));
    static int looks;
    looks                   = 0;
    device.hal().buttonDown = +[](void *)
    {
        return ++looks < 5;
    };
    device.reset(EMBR_BOOT_RESET_PIN);
    EXPECT_EQ(device.mode(), SimDevice::Mode::App);
    EXPECT_EQ(looks, 5);
}

/** A port that can't keep a mark: every start checks the body, whatever the option says. */
TEST(
    BootDecision,
    B53_WithoutAPlaceForTheMarkTheBodyIsChecked
)
{
    for (const bool bCanRead : {false, true})
    {
        auto options            = deviceOptions();
        options.bWakeHeaderOnly = true;
        SimDevice device(options);
        if (bCanRead)
        {
            device.hal().wakeMarkWrite = nullptr;
        }
        else
        {
            device.hal().wakeMarkRead = nullptr;
        }
        installed(device, makePackage(AppKind::Good, 1U));
        const uint64_t before = device.checkedBytes();
        device.sleepAndWake();
        EXPECT_EQ(device.mode(), SimDevice::Mode::App);
        EXPECT_GT(device.checkedBytes(), before);
    }
}
