/**
 * @file DeviceUpdaterTest.cpp
 * @brief `embr::boot::DeviceUpdater` against the simulated device: the
 *        1200-baud touch, finding the bootloader by chip ID, running
 *        `Updater`, and waiting for the app to come back.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/DeviceUpdater.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace embr::boot::test;
using embr::boot::DeviceSerialIdentity;
using embr::boot::DeviceUpdateProgress;
using embr::boot::DeviceUpdater;
using embr::boot::DeviceUpdaterConfig;
using embr::boot::DeviceUpdateStage;
using embr::link::SerialPortInfo;
using embr::link::SerialTouchResult;

namespace
{

constexpr uint32_t kV1 = 0x01000000U;
constexpr uint32_t kV2 = 0x02000000U;

constexpr const char *kAppPrefix        = "APP-";
constexpr const char *kBootloaderPrefix = "BL-";
constexpr const char *kAppPort          = "/dev/cu.usbmodemDEV1";
constexpr const char *kBootloaderPort   = "/dev/cu.usbmodemDEV2";
constexpr const char *kUid              = "0123456789AB";

DeviceSerialIdentity
testIdentity()
{
    DeviceSerialIdentity id;
    id.appSerialPrefix        = kAppPrefix;
    id.bootloaderSerialPrefix = kBootloaderPrefix;
    id.deviceLabel            = "test board";
    id.busyHint               = "close the host app first";
    return id;
}

/** @brief A device running @p kV1 on the simulated device, as the OS lists it. */
class DeviceUpdaterTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        m_device.install(makePackage(AppKind::Good, kV1).bytes());
        m_device.powerOn();
        m_device.run(1000);
        ASSERT_EQ(m_device.mode(), SimDevice::Mode::App);
    }

    /** @brief The port the device shows, by its mode. Each listing lets
     *         10 ms of the device's time pass, as a host's polling would. */
    std::vector<SerialPortInfo> ports()
    {
        m_device.run(10);
        SerialPortInfo info;
        info.vid = 0x0483U;
        info.pid = 0x5740U;
        if (m_device.mode() == SimDevice::Mode::App)
        {
            info.port         = kAppPort;
            info.serialNumber = std::string(kAppPrefix) + kUid;
        }
        else if (m_device.mode() == SimDevice::Mode::Bootloader)
        {
            info.port         = kBootloaderPort;
            info.serialNumber = std::string(kBootloaderPrefix) + kUid;
        }
        else
        {
            return {};
        }
        return {info};
    }

    DeviceUpdaterConfig config(
        const std::string &port = kAppPort
    )
    {
        DeviceUpdaterConfig cfg;
        cfg.identity   = testIdentity();
        cfg.port       = port;
        cfg.enumerator = [this]
        {
            return ports();
        };
        cfg.touch = [this](const std::string &touched)
        {
            m_touches.push_back(touched);
            enterBootloader(m_device);
            return SerialTouchResult::Touched;
        };
        cfg.openTransport = [this](
                                const std::string &opened
                            ) -> std::unique_ptr<embr::boot::ByteTransport>
        {
            m_opened.push_back(opened);
            return std::make_unique<SimTransport>(m_device);
        };
        cfg.bootloaderTimeout = std::chrono::milliseconds(300);
        cfg.appTimeout        = std::chrono::milliseconds(300);
        cfg.openRetryTimeout  = std::chrono::milliseconds(100);
        cfg.pollInterval      = std::chrono::milliseconds(5);
        return cfg;
    }

    SimDevice                m_device{deviceOptions()};
    std::vector<std::string> m_touches;
    std::vector<std::string> m_opened;
};

} // namespace

TEST_F(
    DeviceUpdaterTest,
    FollowsTheDeviceThroughItsBootloaderAndBack
)
{
    std::vector<DeviceUpdateStage> stages;
    DeviceUpdater                  job(config());
    const auto                     result = job.run(
        makePackage(AppKind::Good, kV2),
        [&stages](const DeviceUpdateProgress &progress)
        {
            if (stages.empty() || (stages.back() != progress.stage))
            {
                stages.push_back(progress.stage);
            }
        }
    );

    ASSERT_TRUE(result.bOk) << result.message;
    EXPECT_EQ(m_touches, std::vector<std::string>{kAppPort});
    EXPECT_EQ(m_opened, std::vector<std::string>{kBootloaderPort});
    EXPECT_EQ(m_device.mode(), SimDevice::Mode::App);
    EXPECT_EQ(m_device.appVersion(), kV2);
    EXPECT_EQ(result.appPort, kAppPort);
    EXPECT_EQ(
        stages, (std::vector<DeviceUpdateStage>{
                    DeviceUpdateStage::Touching,
                    DeviceUpdateStage::WaitingForBootloader,
                    DeviceUpdateStage::Updating,
                    DeviceUpdateStage::WaitingForApp, DeviceUpdateStage::Done})
    );
}

TEST_F(
    DeviceUpdaterTest,
    LeavesAPortAnotherProgramHolds
)
{
    auto cfg  = config();
    cfg.touch = [](const std::string &)
    {
        return SerialTouchResult::Busy;
    };
    DeviceUpdater job(cfg);
    const auto    result = job.run(makePackage(AppKind::Good, kV2));

    EXPECT_FALSE(result.bOk);
    EXPECT_NE(
        result.message.find("close the host app first"), std::string::npos
    ) << result.message;
    EXPECT_FALSE(result.update.has_value());
    EXPECT_EQ(m_device.appVersion(), kV1);
}

TEST_F(
    DeviceUpdaterTest,
    StartsFromUpdateModeWithoutATouch
)
{
    enterBootloader(m_device);
    DeviceUpdater job(config(kBootloaderPort));
    const auto    result = job.run(makePackage(AppKind::Good, kV2));

    ASSERT_TRUE(result.bOk) << result.message;
    EXPECT_TRUE(m_touches.empty());
    EXPECT_EQ(m_device.appVersion(), kV2);
    EXPECT_EQ(result.appPort, kAppPort);
}

TEST_F(
    DeviceUpdaterTest,
    OpensTcpDirectlyWithoutTouchOrSearch
)
{
    enterBootloader(m_device);
    DeviceUpdater job(config("tcp:127.0.0.1:9999"));
    const auto    result = job.run(makePackage(AppKind::Good, kV2));

    ASSERT_TRUE(result.bOk) << result.message;
    EXPECT_TRUE(m_touches.empty());
    EXPECT_EQ(m_opened, std::vector<std::string>{"tcp:127.0.0.1:9999"});
    m_device.run(1000);
    EXPECT_EQ(m_device.mode(), SimDevice::Mode::App);
    EXPECT_EQ(m_device.appVersion(), kV2);
    EXPECT_TRUE(result.appPort.empty());
}

TEST_F(
    DeviceUpdaterTest,
    GivesUpWhenNoBootloaderAppears
)
{
    auto cfg  = config();
    cfg.touch = [](const std::string &)
    {
        return SerialTouchResult::Touched;
    };
    DeviceUpdater job(cfg);
    const auto    result = job.run(makePackage(AppKind::Good, kV2));

    EXPECT_FALSE(result.bOk);
    EXPECT_NE(
        result.message.find(std::string(kBootloaderPrefix) + kUid),
        std::string::npos
    ) << result.message;
    EXPECT_TRUE(m_opened.empty());
    EXPECT_EQ(m_device.appVersion(), kV1);
}

TEST_F(
    DeviceUpdaterTest,
    ReportsTheUpdatersError
)
{
    DeviceUpdater   job(config());
    fu::PackageInfo info;
    info.boardId       = EMBR_REF_BOARD_ID + 1U;
    info.loadAddress   = EMBR_REF_APP_LOAD_ADDRESS;
    info.version       = kV2;
    const auto package = fu::PackageBuilder::build(
        makeAppBody(2048, AppKind::Good, 0), info, testKey(), 0
    );
    const auto result = job.run(package);

    EXPECT_FALSE(result.bOk);
    ASSERT_TRUE(result.update.has_value());
    EXPECT_EQ(result.update->error, fu::UpdateError::WrongBoard);
    EXPECT_NE(result.message.find("wrong-board"), std::string::npos)
        << result.message;
}

TEST_F(
    DeviceUpdaterTest,
    RefusesAPortThatDoesNotMatchTheIdentity
)
{
    DeviceUpdater job(config("/dev/cu.somethingElse"));
    const auto    result = job.run(makePackage(AppKind::Good, kV2));

    EXPECT_FALSE(result.bOk);
    EXPECT_TRUE(m_touches.empty());
    EXPECT_EQ(m_device.appVersion(), kV1);
}

TEST(
    DeviceUpdaterIdentity,
    ExtractsChipIdAndPrefersAppPort
)
{
    EXPECT_EQ(
        DeviceUpdater::deviceUid("APP-ABC", kAppPrefix, kBootloaderPrefix),
        "ABC"
    );
    EXPECT_EQ(
        DeviceUpdater::deviceUid("BL-ABC", kAppPrefix, kBootloaderPrefix), "ABC"
    );
    EXPECT_EQ(
        DeviceUpdater::deviceUid("APP-", kAppPrefix, kBootloaderPrefix), ""
    );
    EXPECT_EQ(
        DeviceUpdater::deviceUid("ABC", kAppPrefix, kBootloaderPrefix), ""
    );
    EXPECT_EQ(DeviceUpdater::deviceUid("APP-ABC", "", ""), "");

    SerialPortInfo blPort;
    blPort.port         = "/dev/ttyACM0";
    blPort.serialNumber = "BL-1";
    EXPECT_TRUE(DeviceUpdater::isBootloaderPort(blPort, kBootloaderPrefix));
    EXPECT_FALSE(DeviceUpdater::isBootloaderPort(blPort, ""));

    SerialPortInfo appPort;
    appPort.port         = "/dev/ttyACM1";
    appPort.serialNumber = "APP-1";
    EXPECT_FALSE(DeviceUpdater::isBootloaderPort(appPort, kBootloaderPrefix));

    const auto id = testIdentity();
    EXPECT_EQ(
        DeviceUpdater::findDevicePort({blPort, appPort}, id), appPort.port
    );
    EXPECT_EQ(DeviceUpdater::findDevicePort({blPort}, id), blPort.port);
    EXPECT_FALSE(DeviceUpdater::findDevicePort({}, id).has_value());
}
