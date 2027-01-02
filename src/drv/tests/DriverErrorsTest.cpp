/**
 * @file DriverErrorsTest.cpp
 * @brief Unit tests of Embr driver argument validation, error paths, optional
 *        HAL operations, and edge-case protocol handling across all drivers.
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/backlight/backlight.h>
#include <embr/drv/bme280/bme280.h>
#include <embr/drv/encoder/encoder.h>
#include <embr/drv/led/led.h>
#include <embr/drv/serial_uart/serial_uart.h>
#include <embr/drv/serial_usb/serial_usb.h>
#include <embr/drv/spi_nor/spi_nor.h>
#include <embr/drv/st7789/st7789.h>
#include <embr/hal/gpio.h>
#include <embr/hal/i2c.h>
#include <embr/hal/pwm.h>
#include <embr/hal/quad_timer.h>
#include <embr/hal/spi.h>
#include <embr/hal/uart.h>
#include <embr/hal/usb_pcd.h>
#include <embr/os/host.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

using namespace embr::drv::test;

template <typename Enum>
constexpr Enum
outOfRange
(
    int value
)
{
    // Out of range on purpose to verify driver rejection.
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    return static_cast<Enum>(value);
}

embrDrvSerialUsbConfig_t
usbConfig
(
    embrHalUsbPcd_t pcd
)
{
    return embrDrvSerialUsbConfig_t{
        .pPcdCfg       = nullptr,
        .pcd           = pcd,
        .rxTask        = nullptr,
        .rxSignal      = 0U,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Embr",
        .pProduct      = "Embr Test Device",
        .pSerialPrefix = "VXD-",
    };
}

embrDrvSerialUartConfig_t
uartConfig
(
    embrHalUart_t uart
)
{
    return embrDrvSerialUartConfig_t{
        .pUartCfg   = nullptr,
        .uart       = uart,
        .rxTask     = nullptr,
        .rxSignal   = 0U,
        .rxWakeByte = 0x00U,
    };
}

embrDrvSt7789Config_t
displayConfig
(
    FakeSpi  &spi,
    FakeGpio &cs,
    FakeGpio &dc,
    FakeGpio &rst
)
{
    return embrDrvSt7789Config_t{
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .orientation = EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT,
        .pixelFormat = EMBR_DRV_DISPLAY_PIXEL_FORMAT_RGB565,
    };
}

void
usbSetup
(
    embrDrvSerialUsbDev_t        &dev,
    const std::array<uint8_t, 8> &setup
)
{
    embrDrvSerialUsbOnSetupIsr(&dev, setup.data());
}

constexpr std::array<uint8_t, 8> kSetConfig1 = {
    0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
};

constexpr std::array<uint8_t, 8> kDtrOn = {
    0x21U, 0x22U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
};

constexpr std::array<uint8_t, 8> kDtrOff = {
    0x21U, 0x22U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
};

/** @brief Minimal idle SPI NOR responder (256 KB Winbond ID, never busy). */
struct FakeSpiNorBus
{
    int      transfers     = 0;
    uint32_t lastTimeoutMs = 0U;

    static embrHalStatus_t transfer(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len,
        uint32_t       timeoutMs
    )
    {
        auto *pSelf = static_cast<FakeSpiNorBus *>(pCtx);
        pSelf->transfers++;
        pSelf->lastTimeoutMs = timeoutMs;
        if (pRx != nullptr)
        {
            std::memset(pRx, 0, len);
            if (pTx != nullptr && len >= 4U && pTx[0] == 0x9FU)
            {
                pRx[1] = 0xEFU;
                pRx[2] = 0x40U;
                pRx[3] = 0x12U;
            }
        }
        return EMBR_HAL_OK;
    }

    embrHalSpi_t asHal()
    {
        static const embrHalSpiOps_t kOps = {
            .transmit    = nullptr,
            .transmitDma = nullptr,
            .transfer    = &FakeSpiNorBus::transfer,
            .start       = nullptr,
            .cancel      = nullptr,
        };
        embrHalSpi_t out{};
        out.pOps = &kOps;
        out.pCtx = this;
        return out;
    }
};

/** @brief Minimal idle BME280 I2C responder (ready immediately, no polling). */
struct FakeBme280Bus
{
    int transfers = 0;

    static embrHalStatus_t transfer(
        void          *pCtx,
        uint8_t        addr,
        const uint8_t *pTx,
        uint16_t       txLen,
        uint8_t       *pRx,
        uint16_t       rxLen,
        uint32_t       timeoutMs
    )
    {
        (void)addr;
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeBme280Bus *>(pCtx);
        pSelf->transfers++;
        if (pRx != nullptr && rxLen > 0U)
        {
            std::memset(pRx, 0, rxLen);
            if (pTx != nullptr && txLen >= 1U && pTx[0] == 0xD0U)
            {
                pRx[0] = EMBR_DRV_BME280_CHIP_ID;
            }
        }
        return EMBR_HAL_OK;
    }

    embrHalI2c_t asHal()
    {
        static const embrHalI2cOps_t kOps = {
            .transfer = &FakeBme280Bus::transfer,
            .start    = nullptr,
            .cancel   = nullptr,
        };
        embrHalI2c_t out{};
        out.pOps = &kOps;
        out.pCtx = this;
        return out;
    }
};

} // namespace

/* ==== USB CDC-ACM ========================================================= */

TEST(
    DriverErrorsTest,
    UsbInitRejectsNullFactoryFailureMissingOpsAndInterruptContext
)
{
    FakeUsbPcd   pcd;
    const FakeOs os;

    embrDrvSerialUsbDev_t dev{};
    const auto            validCfg = usbConfig(pcd.asHal());

    EXPECT_FALSE(embrDrvSerialUsbInit(nullptr, &validCfg));
    EXPECT_FALSE(pcd.bStarted);
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, nullptr));
    EXPECT_FALSE(embrDrvSerialUsbIsPresent(&dev));

    const embrHalUsbPcdConfig_t hwPcdCfg{};
    auto                        factoryCfg = validCfg;
    factoryCfg.pcd                         = embrHalUsbPcd_t{};
    factoryCfg.pPcdCfg                     = &hwPcdCfg;
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &factoryCfg));
    EXPECT_FALSE(embrDrvSerialUsbIsPresent(&dev));

    const embrHalUsbPcd_t basePcd      = pcd.asHal();
    embrHalUsbPcdOps_t    noPresentOps = *basePcd.pOps;
    noPresentOps.isHwPresent           = nullptr;
    const auto noPresentCfg =
        usbConfig(embrHalUsbPcd_t{.pOps = &noPresentOps, .pCtx = &pcd});
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &noPresentCfg));
    EXPECT_FALSE(embrDrvSerialUsbIsPresent(&dev));
    EXPECT_FALSE(pcd.bStarted);

    embrHalUsbPcdOps_t noStartOps = *basePcd.pOps;
    noStartOps.start              = nullptr;
    const auto noStartCfg =
        usbConfig(embrHalUsbPcd_t{.pOps = &noStartOps, .pCtx = &pcd});
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &noStartCfg));
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));

    embrOsHostInterruptBegin();
    const bool bInitInIrq = embrDrvSerialUsbInit(&dev, &validCfg);
    embrOsHostInterruptEnd();
    EXPECT_FALSE(bInitInIrq);
    EXPECT_FALSE(pcd.bStarted);
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));
}

TEST(
    DriverErrorsTest,
    UsbNullAndUnconfiguredQueriesReturnSafeDefaults
)
{
    FakeUsbPcd   pcd;
    const FakeOs os;

    embrDrvSerialUsbSetRxTask(nullptr, FakeOs::task(), FakeOs::kSignal);
    EXPECT_FALSE(embrDrvSerialUsbIsPresent(nullptr));
    EXPECT_FALSE(embrDrvSerialUsbIsReady(nullptr));
    EXPECT_FALSE(embrDrvSerialUsbIsDtrActive(nullptr));
    EXPECT_EQ(embrDrvSerialUsbLineCodingBaud(nullptr), 0U);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(nullptr), 0U);
    embrDrvSerialUsbIrqHandler(nullptr);

    embrDrvSerialUsbDev_t dev{};
    pcd.bPresent   = false;
    const auto cfg = usbConfig(pcd.asHal());
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &cfg));
    EXPECT_FALSE(embrDrvSerialUsbIsDtrActive(&dev));

    pcd.bPresent = true;
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));
    EXPECT_FALSE(embrDrvSerialUsbIsDtrActive(&dev));
    embrDrvSerialUsbIrqHandler(&dev);
    EXPECT_TRUE(embrDrvSerialUsbIsPresent(&dev));
}

TEST(
    DriverErrorsTest,
    UsbReadWriteBadArgsPartialReadZeroRxAndStoppedScheduler
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    embrDrvSerialUsbDev_t dev{};
    auto                  cfg = usbConfig(pcd.asHal());
    cfg.rxTask                = FakeOs::task();
    cfg.rxSignal              = FakeOs::kSignal;
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfig1);
    (void)embrDrvSerialUsbTakeEvents(&dev);
    (void)FakeOs::signals();

    // Zero-length Bulk OUT packet re-arms RX without signalling the task.
    ASSERT_NE(pcd.pArmedRxBuf, nullptr);
    pcd.pArmedRxBuf = nullptr;
    pcd.lastRxCount = 0U;
    embrDrvSerialUsbOnDataOutIsr(&dev, 1U);
    EXPECT_NE(pcd.pArmedRxBuf, nullptr);
    EXPECT_EQ(FakeOs::signals(), 0U);

    // Queue 5 bytes, verify invalid reads leave them intact, then read in 2+3.
    const std::array<uint8_t, 5> rxBytes = {0x10U, 0x20U, 0x30U, 0x40U, 0x50U};
    std::memcpy(pcd.pArmedRxBuf, rxBytes.data(), rxBytes.size());
    pcd.lastRxCount = static_cast<uint32_t>(rxBytes.size());
    embrDrvSerialUsbOnDataOutIsr(&dev, 1U);

    std::array<uint8_t, 5> out{};
    EXPECT_EQ(embrDrvSerialUsbRead(nullptr, out.data(), out.size()), 0U);
    EXPECT_EQ(embrDrvSerialUsbRead(&dev, nullptr, out.size()), 0U);
    EXPECT_EQ(embrDrvSerialUsbRead(&dev, out.data(), 0U), 0U);

    ASSERT_EQ(embrDrvSerialUsbRead(&dev, out.data(), 2U), 2U);
    EXPECT_EQ(out[0], 0x10U);
    EXPECT_EQ(out[1], 0x20U);
    ASSERT_EQ(embrDrvSerialUsbRead(&dev, out.data(), out.size()), 3U);
    EXPECT_EQ(out[0], 0x30U);
    EXPECT_EQ(out[1], 0x40U);
    EXPECT_EQ(out[2], 0x50U);

    // Invalid write arguments and write before scheduler runs send nothing.
    pcd.txLog.clear();
    const uint8_t byte = 0x5AU;
    EXPECT_FALSE(embrDrvSerialUsbWrite(nullptr, &byte, 1U));
    EXPECT_FALSE(embrDrvSerialUsbWrite(&dev, nullptr, 1U));
    FakeOs::setRunning(false);
    EXPECT_FALSE(embrDrvSerialUsbWrite(&dev, &byte, 1U));
    EXPECT_TRUE(pcd.txLog.empty());
}

TEST(
    DriverErrorsTest,
    UsbIsrsIgnoreNullUnboundAndUnknownEndpoints
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    embrDrvSerialUsbDev_t                        unbound{};
    const std::array<embrDrvSerialUsbDev_t *, 2> invalidDevs = {
        nullptr,
        &unbound,
    };
    for (embrDrvSerialUsbDev_t *const pDev : invalidDevs)
    {
        embrDrvSerialUsbOnResetIsr(pDev);
        embrDrvSerialUsbOnDisconnectIsr(pDev);
        embrDrvSerialUsbOnSuspendIsr(pDev);
        embrDrvSerialUsbOnResumeIsr(pDev);
        embrDrvSerialUsbOnSetupIsr(pDev, kSetConfig1.data());
        embrDrvSerialUsbOnDataInIsr(pDev, 0U);
        embrDrvSerialUsbOnDataOutIsr(pDev, 0U);
    }

    embrDrvSerialUsbDev_t dev{};
    auto                  cfg = usbConfig(pcd.asHal());
    cfg.rxTask                = FakeOs::task();
    cfg.rxSignal              = FakeOs::kSignal;
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfig1);
    (void)embrDrvSerialUsbTakeEvents(&dev);
    (void)FakeOs::signals();
    pcd.txLog.clear();
    pcd.stalledEps.clear();

    embrDrvSerialUsbOnSetupIsr(&dev, nullptr);
    embrDrvSerialUsbOnDataInIsr(&dev, 2U);
    embrDrvSerialUsbOnDataOutIsr(&dev, 2U);

    EXPECT_TRUE(pcd.txLog.empty());
    EXPECT_TRUE(pcd.stalledEps.empty());
    EXPECT_EQ(FakeOs::signals(), 0U);
    uint8_t byte = 0U;
    EXPECT_EQ(embrDrvSerialUsbRead(&dev, &byte, 1U), 0U);
}

TEST(
    DriverErrorsTest,
    UsbSuspendResumeAndResetWhenIdleOrAlreadySuspended
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd.asHal());
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));

    // Suspend while unconfigured does not report a disconnect; resume stays
    // unconfigured and posts no events.
    embrDrvSerialUsbOnSuspendIsr(&dev);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);
    EXPECT_EQ(pcd.flushedEps, std::vector<uint8_t>({0x81U}));
    embrDrvSerialUsbOnResumeIsr(&dev);
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);

    // Second suspend while already suspended posts no duplicate disconnect;
    // reset while suspended drops configuration without a second disconnect.
    usbSetup(dev, kSetConfig1);
    (void)embrDrvSerialUsbTakeEvents(&dev);
    embrDrvSerialUsbOnSuspendIsr(&dev);
    EXPECT_EQ(
        embrDrvSerialUsbTakeEvents(&dev), EMBR_DRV_SERIAL_USB_EVENT_DISCONNECTED
    );
    embrDrvSerialUsbOnSuspendIsr(&dev);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);

    pcd.openedEps.clear();
    embrDrvSerialUsbOnResetIsr(&dev);
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);
    EXPECT_EQ(pcd.openedEps, std::vector<uint8_t>({0x00U, 0x80U}));

    // DTR latched while unconfigured still posts DISCONNECTED on suspend/reset.
    usbSetup(dev, kDtrOn);
    (void)embrDrvSerialUsbTakeEvents(&dev);
    embrDrvSerialUsbOnSuspendIsr(&dev);
    EXPECT_EQ(
        embrDrvSerialUsbTakeEvents(&dev), EMBR_DRV_SERIAL_USB_EVENT_DISCONNECTED
    );
    embrDrvSerialUsbOnResumeIsr(&dev);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);
    embrDrvSerialUsbOnResetIsr(&dev);
    EXPECT_EQ(
        embrDrvSerialUsbTakeEvents(&dev), EMBR_DRV_SERIAL_USB_EVENT_DISCONNECTED
    );
}

TEST(
    DriverErrorsTest,
    UsbStandardRequestsCoverConfigStatusInterfaceAndClearFeature
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd.asHal());
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));

    constexpr std::array<uint8_t, 8> kGetConfig = {
        0x80U, 0x08U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U,
    };
    usbSetup(dev, kGetConfig);
    ASSERT_FALSE(pcd.txLog.empty());
    EXPECT_EQ(pcd.txLog.back().data, std::vector<uint8_t>({0x00U}));

    usbSetup(dev, kSetConfig1);
    EXPECT_EQ(dev.ep0State, EMBR_DRV_SERIAL_USB_EP0_STATUS_IN);
    embrDrvSerialUsbOnDataInIsr(&dev, 0U);
    EXPECT_EQ(dev.ep0State, EMBR_DRV_SERIAL_USB_EP0_IDLE);

    usbSetup(dev, kGetConfig);
    EXPECT_EQ(pcd.txLog.back().data, std::vector<uint8_t>({0x01U}));

    constexpr std::array<uint8_t, 8> kGetStatus = {
        0x80U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x02U, 0x00U,
    };
    constexpr std::array<uint8_t, 8> kGetInterface = {
        0x81U, 0x0AU, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x00U,
    };
    usbSetup(dev, kGetStatus);
    EXPECT_EQ(pcd.txLog.back().data, std::vector<uint8_t>({0x00U, 0x00U}));
    usbSetup(dev, kGetInterface);
    EXPECT_EQ(pcd.txLog.back().data, std::vector<uint8_t>({0x00U}));

    struct StatusReqCase
    {
        const char            *pName;
        std::array<uint8_t, 8> setup;
        bool                   bClearsStall;
        uint8_t                clearedEp;
    };
    const std::array<StatusReqCase, 5> statusCases = {
        {
            {
                .pName        = "SET_FEATURE",
                .setup        = {0x00U, 0x03U, 0U, 0U, 0U, 0U, 0U, 0U},
                .bClearsStall = false,
                .clearedEp    = 0U,
            },
            {
                .pName        = "SET_INTERFACE",
                .setup        = {0x01U, 0x0BU, 0U, 0U, 0U, 0U, 0U, 0U},
                .bClearsStall = false,
                .clearedEp    = 0U,
            },
            {
                .pName        = "CLEAR_FEATURE endpoint halt",
                .setup        = {0x02U, 0x01U, 0U, 0U, 0x81U, 0U, 0U, 0U},
                .bClearsStall = true,
                .clearedEp    = 0x81U,
            },
            {
                .pName        = "CLEAR_FEATURE endpoint non-halt",
                .setup        = {0x02U, 0x01U, 1U, 0U, 0x81U, 0U, 0U, 0U},
                .bClearsStall = false,
                .clearedEp    = 0U,
            },
            {
                .pName        = "CLEAR_FEATURE device recipient",
                .setup        = {0x00U, 0x01U, 0U, 0U, 0U, 0U, 0U, 0U},
                .bClearsStall = false,
                .clearedEp    = 0U,
            },
        },
    };
    for (const StatusReqCase &tc : statusCases)
    {
        SCOPED_TRACE(tc.pName);
        pcd.txLog.clear();
        pcd.stalledEps.clear();
        pcd.clearedStallEps.clear();
        usbSetup(dev, tc.setup);
        ASSERT_EQ(pcd.txLog.size(), 1U);
        EXPECT_TRUE(pcd.txLog[0].data.empty());
        EXPECT_TRUE(pcd.stalledEps.empty());
        if (tc.bClearsStall)
        {
            EXPECT_EQ(
                pcd.clearedStallEps, std::vector<uint8_t>({tc.clearedEp})
            );
        }
        else
        {
            EXPECT_TRUE(pcd.clearedStallEps.empty());
        }
    }
}

TEST(
    DriverErrorsTest,
    UsbEp0EdgeCasesZeroLengthExactPacketMissingUidAndStalls
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    const std::string     exactMfr(31U, 'M');
    const embrHalUsbPcd_t basePcd  = pcd.asHal();
    embrHalUsbPcdOps_t    noUidOps = *basePcd.pOps;
    noUidOps.getDeviceUid          = nullptr;

    embrDrvSerialUsbDev_t dev{};
    auto cfg = usbConfig(embrHalUsbPcd_t{.pOps = &noUidOps, .pCtx = &pcd});
    cfg.pManufacturer = exactMfr.c_str();
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));

    // Zero-length GET_DESCRIPTOR sends an empty packet.
    pcd.txLog.clear();
    constexpr std::array<uint8_t, 8> kGetDevZero = {
        0x80U, 0x06U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    usbSetup(dev, kGetDevZero);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_TRUE(pcd.txLog[0].data.empty());

    // Exact 64-byte string asked with wLength=64 sends no ZLP and exits
    // STATUS_OUT on EP0 DataOut without modifying line coding.
    pcd.txLog.clear();
    constexpr std::array<uint8_t, 8> kGetMfrExact64 = {
        0x80U, 0x06U, 0x01U, 0x03U, 0x09U, 0x04U, 0x40U, 0x00U,
    };
    usbSetup(dev, kGetMfrExact64);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_EQ(pcd.txLog[0].data.size(), 64U);
    embrDrvSerialUsbOnDataInIsr(&dev, 0U);
    EXPECT_EQ(pcd.txLog.size(), 1U);
    EXPECT_EQ(dev.ep0State, EMBR_DRV_SERIAL_USB_EP0_STATUS_OUT);
    embrDrvSerialUsbOnDataOutIsr(&dev, 0U);
    EXPECT_EQ(dev.ep0State, EMBR_DRV_SERIAL_USB_EP0_IDLE);
    EXPECT_EQ(embrDrvSerialUsbLineCodingBaud(&dev), 115200U);

    // Without getDeviceUid, serial string falls back to 12 zero hex digits.
    pcd.txLog.clear();
    constexpr std::array<uint8_t, 8> kGetSerial = {
        0x80U, 0x06U, 0x03U, 0x03U, 0x09U, 0x04U, 0x40U, 0x00U,
    };
    usbSetup(dev, kGetSerial);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    std::string serial;
    for (size_t i = 2U; i + 1U < pcd.txLog[0].data.size(); i += 2U)
    {
        serial.push_back(static_cast<char>(pcd.txLog[0].data[i]));
    }
    EXPECT_EQ(serial, "VXD-000000000000");

    // Unsupported descriptor type and vendor request both stall EP0 IN and OUT.
    constexpr std::array<std::array<uint8_t, 8>, 2> kStallReqs = {
        {
            {0x80U, 0x06U, 0x00U, 0x06U, 0x00U, 0x00U, 0x0AU, 0x00U},
            {0xC0U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x04U, 0x00U},
        },
    };
    for (const auto &req : kStallReqs)
    {
        pcd.stalledEps.clear();
        usbSetup(dev, req);
        EXPECT_EQ(pcd.stalledEps, std::vector<uint8_t>({0x80U, 0x00U}));
    }
}

TEST(
    DriverErrorsTest,
    UsbCdcClassEdgeCasesAndIdempotentDtr
)
{
    FakeUsbPcd   pcd;
    const FakeOs os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd.asHal());
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfig1);
    (void)embrDrvSerialUsbTakeEvents(&dev);

    // SET_LINE_CODING with wrong wLength leaves baud untouched and does not
    // arm EP0 RX for line coding.
    pcd.txLog.clear();
    pcd.pEp0RxBuf                                     = nullptr;
    constexpr std::array<uint8_t, 8> kShortLineCoding = {
        0x21U, 0x20U, 0x00U, 0x00U, 0x00U, 0x00U, 0x04U, 0x00U,
    };
    usbSetup(dev, kShortLineCoding);
    EXPECT_EQ(pcd.pEp0RxBuf, nullptr);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_TRUE(pcd.txLog[0].data.empty());
    EXPECT_EQ(embrDrvSerialUsbLineCodingBaud(&dev), 115200U);

    // SEND_BREAK succeeds with status IN; unknown CDC class request stalls.
    pcd.txLog.clear();
    pcd.stalledEps.clear();
    constexpr std::array<uint8_t, 8> kSendBreak = {
        0x21U, 0x23U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    usbSetup(dev, kSendBreak);
    ASSERT_EQ(pcd.txLog.size(), 1U);
    EXPECT_TRUE(pcd.txLog[0].data.empty());
    EXPECT_TRUE(pcd.stalledEps.empty());

    constexpr std::array<uint8_t, 8> kUnknownCdc = {
        0x21U, 0x24U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    usbSetup(dev, kUnknownCdc);
    EXPECT_EQ(pcd.stalledEps, std::vector<uint8_t>({0x80U, 0x00U}));

    // Repeating DTR=0 while already low or DTR=1 while already high posts no
    // events and does not flush EP1 IN.
    pcd.flushedEps.clear();
    usbSetup(dev, kDtrOff);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);
    EXPECT_TRUE(pcd.flushedEps.empty());

    usbSetup(dev, kDtrOn);
    EXPECT_EQ(
        embrDrvSerialUsbTakeEvents(&dev), EMBR_DRV_SERIAL_USB_EVENT_DTR_ASSERTED
    );
    usbSetup(dev, kDtrOn);
    EXPECT_EQ(embrDrvSerialUsbTakeEvents(&dev), 0U);
    EXPECT_TRUE(embrDrvSerialUsbIsDtrActive(&dev));
    EXPECT_TRUE(pcd.flushedEps.empty());
}

/* ==== UART ================================================================ */

TEST(
    DriverErrorsTest,
    UartInitRejectsBadArgsFactoryFailureInterruptContextAndAllowsNoRxIrq
)
{
    FakeUart     hw;
    const FakeOs os;

    embrDrvSerialUartDev_t dev{};
    const auto             validCfg = uartConfig(hw.asHal());

    EXPECT_FALSE(embrDrvSerialUartInit(nullptr, &validCfg));
    EXPECT_FALSE(hw.bRxIrqEnabled);
    EXPECT_FALSE(embrDrvSerialUartInit(&dev, nullptr));

    const embrHalUartConfig_t hwUartCfg{};
    auto                      factoryCfg = validCfg;
    factoryCfg.uart                      = embrHalUart_t{};
    factoryCfg.pUartCfg                  = &hwUartCfg;
    EXPECT_FALSE(embrDrvSerialUartInit(&dev, &factoryCfg));

    embrOsHostInterruptBegin();
    const bool bInitInIrq = embrDrvSerialUartInit(&dev, &validCfg);
    embrOsHostInterruptEnd();
    EXPECT_FALSE(bInitInIrq);
    EXPECT_FALSE(hw.bRxIrqEnabled);

    const embrHalUart_t baseUart = hw.asHal();
    embrHalUartOps_t    noRxIrq  = *baseUart.pOps;
    noRxIrq.enableRxIrq          = nullptr;
    embrHalUart_t pollOnlyUart{};
    pollOnlyUart.pOps  = &noRxIrq;
    pollOnlyUart.pCtx  = &hw;
    const auto noRxCfg = uartConfig(pollOnlyUart);
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &noRxCfg));
    EXPECT_FALSE(hw.bRxIrqEnabled);
    const uint8_t byte = 0x3CU;
    EXPECT_TRUE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    EXPECT_EQ(hw.blockingTx, std::vector<uint8_t>({0x3CU}));
}

TEST(
    DriverErrorsTest,
    UartReadWriteStringAndIsrGuardsPreserveState
)
{
    FakeUart     hw;
    const FakeOs os;

    embrDrvSerialUartDev_t uninit{};
    embrDrvSerialUartSetRxTask(nullptr, FakeOs::task(), FakeOs::kSignal);
    embrDrvSerialUartOnRxByteIsr(nullptr, 0x42U);
    embrDrvSerialUartOnTxEmptyIsr(nullptr);
    embrDrvSerialUartOnTxEmptyIsr(&uninit);
    embrDrvSerialUartIrqHandler(nullptr);

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(hw.asHal());
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));
    embrDrvSerialUartIrqHandler(&dev);

    // Queue 4 bytes, verify invalid reads do not consume them, then read 2+2.
    const std::array<uint8_t, 4> rxBytes = {0xA1U, 0xB2U, 0xC3U, 0xD4U};
    for (const uint8_t b : rxBytes)
    {
        embrDrvSerialUartOnRxByteIsr(&dev, b);
    }

    std::array<uint8_t, 4> out{};
    EXPECT_EQ(embrDrvSerialUartRead(nullptr, out.data(), out.size()), 0U);
    EXPECT_EQ(embrDrvSerialUartRead(&dev, nullptr, out.size()), 0U);
    EXPECT_EQ(embrDrvSerialUartRead(&dev, out.data(), 0U), 0U);

    ASSERT_EQ(embrDrvSerialUartRead(&dev, out.data(), 2U), 2U);
    EXPECT_EQ(out[0], 0xA1U);
    EXPECT_EQ(out[1], 0xB2U);
    ASSERT_EQ(embrDrvSerialUartRead(&dev, out.data(), out.size()), 2U);
    EXPECT_EQ(out[0], 0xC3U);
    EXPECT_EQ(out[1], 0xD4U);

    // Null/empty writes do not invoke the HAL transmit path.
    const uint8_t byte = 0x7FU;
    EXPECT_FALSE(embrDrvSerialUartWrite(nullptr, &byte, 1U));
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, nullptr, 1U));
    embrDrvSerialUartWriteStr(nullptr, "hi");
    embrDrvSerialUartWriteStr(&dev, nullptr);
    embrDrvSerialUartWritePollingStr(nullptr, "hi");
    embrDrvSerialUartWritePollingStr(&dev, nullptr);
    embrDrvSerialUartWritePollingStr(&dev, "");
    EXPECT_EQ(hw.blockingCalls, 0);
    EXPECT_TRUE(hw.blockingTx.empty());
}

TEST(
    DriverErrorsTest,
    UartWritesBlockingWithoutATransmitInterrupt
)
{
    FakeUart     hw;
    const FakeOs os(true);

    const embrHalUart_t baseUart = hw.asHal();
    embrHalUartOps_t    ops      = *baseUart.pOps;
    ops.setTxIrq                 = nullptr;
    const auto cfg =
        uartConfig(embrHalUart_t{.pOps = &ops, .pCtx = baseUart.pCtx});

    embrDrvSerialUartDev_t dev{};
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));
    // An interrupt with nothing to send writes nothing.
    embrDrvSerialUartOnTxEmptyIsr(&dev);
    const uint8_t byte = 0x55U;
    EXPECT_TRUE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    EXPECT_EQ(hw.blockingTx, std::vector<uint8_t>({0x55U}));
    EXPECT_TRUE(hw.isrTx.empty());
}

/* ==== ST7789 ============================================================== */

TEST(
    DriverErrorsTest,
    St7789InitRejectsNullAndFailingHardwareFactories
)
{
    FakeGpio     cs;
    FakeGpio     dc;
    FakeGpio     rst;
    FakeSpi      spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    const FakeOs os(true);

    const auto                validCfg = displayConfig(spi, cs, dc, rst);
    const embrHalGpioConfig_t gpioHwCfg{};
    const embrHalSpiConfig_t  spiHwCfg{};

    embrDrvSt7789Dev_t lcd{};
    EXPECT_FALSE(embrDrvSt7789Init(nullptr, &validCfg));
    EXPECT_FALSE(embrDrvSt7789Init(&lcd, nullptr));

    struct HwConfigs
    {
        const embrHalGpioConfig_t *pGpio;
        const embrHalSpiConfig_t  *pSpi;
    };
    const HwConfigs hwConfigs = {.pGpio = &gpioHwCfg, .pSpi = &spiHwCfg};

    struct FactoryCase
    {
        const char *pName;
        void (*mutate)(embrDrvSt7789Config_t &cfg, const HwConfigs &hw);
    };
    const std::array<FactoryCase, 4> cases = {
        {
            {
                .pName = "CS GPIO factory",
                .mutate =
                    [](embrDrvSt7789Config_t &cfg, const HwConfigs &hw)
                {
                    cfg.cs     = embrHalGpio_t{};
                    cfg.pCsCfg = hw.pGpio;
                },
            },
            {
                .pName = "DC GPIO factory",
                .mutate =
                    [](embrDrvSt7789Config_t &cfg, const HwConfigs &hw)
                {
                    cfg.dc     = embrHalGpio_t{};
                    cfg.pDcCfg = hw.pGpio;
                },
            },
            {
                .pName = "RST GPIO factory",
                .mutate =
                    [](embrDrvSt7789Config_t &cfg, const HwConfigs &hw)
                {
                    cfg.rst     = embrHalGpio_t{};
                    cfg.pRstCfg = hw.pGpio;
                },
            },
            {
                .pName = "SPI factory",
                .mutate =
                    [](embrDrvSt7789Config_t &cfg, const HwConfigs &hw)
                {
                    cfg.spi     = embrHalSpi_t{};
                    cfg.pSpiCfg = hw.pSpi;
                },
            },
        },
    };
    for (const FactoryCase &tc : cases)
    {
        SCOPED_TRACE(tc.pName);
        embrDrvSt7789Config_t cfg = validCfg;
        tc.mutate(cfg, hwConfigs);
        embrDrvSt7789Dev_t failed{};
        EXPECT_FALSE(embrDrvSt7789Init(&failed, &cfg));
    }
    EXPECT_TRUE(spi.transfers.empty());
}

TEST(
    DriverErrorsTest,
    St7789RejectsBadFlushArgsAndFallsBackToPollingWithoutScheduler
)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs   os(true);

    int waits = 0;
    os.onWait = [&]
    {
        ++waits;
    };

    embrDrvSt7789Dev_t uninit{};
    embrDrvSt7789WaitIdle(nullptr);
    embrDrvSt7789WaitIdle(&uninit);
    embrDrvSt7789OnTxCpltIsr(nullptr);
    embrDrvSt7789SpiIrqHandler(nullptr);
    embrDrvSt7789DmaTxIrqHandler(nullptr);
    EXPECT_EQ(waits, 0);

    embrDrvSt7789Dev_t lcd{};
    const auto         cfg = displayConfig(spi, cs, dc, rst);
    ASSERT_TRUE(embrDrvSt7789Init(&lcd, &cfg));
    embrDrvSt7789SpiIrqHandler(&lcd);
    embrDrvSt7789DmaTxIrqHandler(&lcd);

    spi.transfers.clear();
    waits                                            = 0;
    alignas(uint32_t) std::array<uint16_t, 2> pixels = {0x1234U, 0xABCDU};

    struct BadFlushCase
    {
        const char         *pName;
        embrDrvSt7789Dev_t *pDev;
        uint16_t            x0;
        uint16_t            y0;
        uint16_t            x1;
        uint16_t            y1;
        uint16_t           *pPixels;
    };
    const std::array<BadFlushCase, 4> badCases = {
        {
            {
                .pName   = "null device",
                .pDev    = nullptr,
                .x0      = 0U,
                .y0      = 0U,
                .x1      = 1U,
                .y1      = 0U,
                .pPixels = pixels.data(),
            },
            {
                .pName   = "null pixels",
                .pDev    = &lcd,
                .x0      = 0U,
                .y0      = 0U,
                .x1      = 1U,
                .y1      = 0U,
                .pPixels = nullptr,
            },
            {
                .pName   = "x1 < x0",
                .pDev    = &lcd,
                .x0      = 2U,
                .y0      = 0U,
                .x1      = 1U,
                .y1      = 0U,
                .pPixels = pixels.data(),
            },
            {
                .pName   = "y1 < y0",
                .pDev    = &lcd,
                .x0      = 0U,
                .y0      = 2U,
                .x1      = 1U,
                .y1      = 1U,
                .pPixels = pixels.data(),
            },
        },
    };
    for (const BadFlushCase &tc : badCases)
    {
        SCOPED_TRACE(tc.pName);
        embrDrvSt7789FlushRect(tc.pDev, tc.x0, tc.y0, tc.x1, tc.y1, tc.pPixels);
    }
    EXPECT_TRUE(spi.transfers.empty());
    EXPECT_EQ(pixels[0], 0x1234U);
    EXPECT_EQ(pixels[1], 0xABCDU);

    // WaitIdle does not block when the scheduler is not running.
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pixels.data());
    ASSERT_TRUE(lcd.bDmaBusy);
    FakeOs::setRunning(false);
    embrDrvSt7789WaitIdle(&lcd);
    EXPECT_EQ(waits, 0);
    EXPECT_TRUE(lcd.bDmaBusy);
    embrDrvSt7789OnTxCpltIsr(&lcd);
    EXPECT_FALSE(lcd.bDmaBusy);
    EXPECT_TRUE(cs.bLevel);

    // FlushRect while scheduler is not running falls back to blocking SPI.
    spi.transfers.clear();
    pixels = {0x1234U, 0xABCDU};
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pixels.data());
    EXPECT_EQ(waits, 0);
    ASSERT_FALSE(spi.transfers.empty());
    const auto &last = spi.transfers.back();
    EXPECT_FALSE(last.bViaDma);
    EXPECT_TRUE(last.bDcIsData);
    EXPECT_TRUE(last.bCsWasLow);
    EXPECT_EQ(last.bytes, std::vector<uint8_t>({0x12U, 0x34U, 0xABU, 0xCDU}));
    EXPECT_TRUE(cs.bLevel);
    EXPECT_FALSE(lcd.bDmaBusy);
}

/* ==== SPI NOR ============================================================= */

TEST(
    DriverErrorsTest,
    SpiNorInitRejectsInvalidConfigsAndAppliesDefaultTimeouts
)
{
    FakeSpiNorBus bus;
    FakeGpio      cs;

    const embrHalSpi_t baseSpi      = bus.asHal();
    embrHalSpiOps_t    noTransferOp = *baseSpi.pOps;
    noTransferOp.transfer           = nullptr;
    embrHalSpi_t spiNoTransfer{};
    spiNoTransfer.pOps = &noTransferOp;
    spiNoTransfer.pCtx = &bus;

    const embrHalGpio_t baseCs    = cs.asHal();
    embrHalGpioOps_t    noWriteOp = *baseCs.pOps;
    noWriteOp.write               = nullptr;
    const embrHalGpio_t csNoWrite = {.pOps = &noWriteOp, .pCtx = &cs};

    const embrDrvSpiNorConfig_t validCfg = {
        .spi               = baseSpi,
        .cs                = baseCs,
        .transferTimeoutMs = 0U,
        .programTimeoutMs  = 0U,
        .eraseTimeoutMs    = 0U,
    };

    embrDrvSpiNor_t dev{};
    EXPECT_EQ(embrDrvSpiNorInit(nullptr, &validCfg), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorInit(&dev, nullptr), EMBR_HAL_INVALID);

    const std::array<embrDrvSpiNorConfig_t, 4> badConfigs = {
        {
            {
                .spi               = embrHalSpi_t{},
                .cs                = baseCs,
                .transferTimeoutMs = 0U,
                .programTimeoutMs  = 0U,
                .eraseTimeoutMs    = 0U,
            },
            {
                .spi               = spiNoTransfer,
                .cs                = baseCs,
                .transferTimeoutMs = 0U,
                .programTimeoutMs  = 0U,
                .eraseTimeoutMs    = 0U,
            },
            {
                .spi               = baseSpi,
                .cs                = embrHalGpio_t{},
                .transferTimeoutMs = 0U,
                .programTimeoutMs  = 0U,
                .eraseTimeoutMs    = 0U,
            },
            {
                .spi               = baseSpi,
                .cs                = csNoWrite,
                .transferTimeoutMs = 0U,
                .programTimeoutMs  = 0U,
                .eraseTimeoutMs    = 0U,
            },
        },
    };
    for (const auto &cfg : badConfigs)
    {
        EXPECT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_INVALID);
    }
    EXPECT_EQ(bus.transfers, 0);

    ASSERT_EQ(embrDrvSpiNorInit(&dev, &validCfg), EMBR_HAL_OK);
    EXPECT_EQ(bus.lastTimeoutMs, 100U);
    EXPECT_EQ(dev.transferTimeoutMs, 100U);
    EXPECT_EQ(dev.programTimeoutMs, 50U);
    EXPECT_EQ(dev.eraseTimeoutMs, 5000U);
}

TEST(
    DriverErrorsTest,
    SpiNorRejectsNullAndOutOfRangeWithoutBusAccess
)
{
    FakeSpiNorBus bus;
    FakeGpio      cs;

    embrDrvSpiNor_t             dev{};
    const embrDrvSpiNorConfig_t cfg = {
        .spi               = bus.asHal(),
        .cs                = cs.asHal(),
        .transferTimeoutMs = 0U,
        .programTimeoutMs  = 0U,
        .eraseTimeoutMs    = 0U,
    };
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);
    bus.transfers = 0;

    embrDrvSpiNorInfo_t info{};
    info.manufacturer = 0x99U;
    EXPECT_EQ(embrDrvSpiNorGetInfo(nullptr, &info), EMBR_HAL_INVALID);
    EXPECT_EQ(info.manufacturer, 0x99U);
    EXPECT_EQ(embrDrvSpiNorGetInfo(&dev, nullptr), EMBR_HAL_INVALID);

    const embrDrvSpiNor_t uninit{};
    uint8_t               status = 0xA5U;
    EXPECT_EQ(embrDrvSpiNorReadStatus(nullptr, &status), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorReadStatus(&uninit, &status), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorReadStatus(&dev, nullptr), EMBR_HAL_INVALID);
    EXPECT_EQ(status, 0xA5U);

    uint8_t        byte = 0xCCU;
    const uint32_t size = dev.info.sizeBytes;
    EXPECT_EQ(embrDrvSpiNorRead(nullptr, 0U, &byte, 1U), EMBR_HAL_INVALID);
    EXPECT_EQ(
        embrDrvSpiNorRead(&dev, size + 4096U, &byte, 1U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(byte, 0xCCU);

    EXPECT_EQ(embrDrvSpiNorErase(nullptr, 0U, 4096U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, size, 4096U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, size - 4096U, 8192U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, size + 4096U, 4096U), EMBR_HAL_INVALID);
    EXPECT_EQ(bus.transfers, 0);
}

/* ==== BME280 ============================================================== */

TEST(
    DriverErrorsTest,
    Bme280InitRejectsNullMissingBusAndInvalidOversampling
)
{
    FakeBme280Bus bus;

    const embrDrvBme280Config_t validCfg = {
        .i2c       = bus.asHal(),
        .address7  = EMBR_DRV_BME280_ADDR_LOW,
        .osrsTemp  = EMBR_DRV_BME280_OSRS_1X,
        .osrsPress = EMBR_DRV_BME280_OSRS_1X,
        .osrsHum   = EMBR_DRV_BME280_OSRS_1X,
        .timeoutMs = 0U,
    };

    embrDrvBme280Dev_t dev{};
    EXPECT_EQ(embrDrvBme280Init(nullptr, &validCfg), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvBme280Init(&dev, nullptr), EMBR_HAL_INVALID);

    struct BadCfgCase
    {
        const char *pName;
        void (*mutate)(embrDrvBme280Config_t &cfg);
    };
    const std::array<BadCfgCase, 4> cases = {
        {
            {
                .pName  = "missing I2C ops",
                .mutate = [](embrDrvBme280Config_t &cfg)
                { cfg.i2c = embrHalI2c_t{}; },
            },
            {
                .pName  = "osrsTemp out of range",
                .mutate = [](embrDrvBme280Config_t &cfg)
                { cfg.osrsTemp = outOfRange<embrDrvBme280Oversampling_t>(6); },
            },
            {
                .pName  = "osrsPress out of range",
                .mutate = [](embrDrvBme280Config_t &cfg)
                { cfg.osrsPress = outOfRange<embrDrvBme280Oversampling_t>(6); },
            },
            {
                .pName  = "osrsHum out of range",
                .mutate = [](embrDrvBme280Config_t &cfg)
                { cfg.osrsHum = outOfRange<embrDrvBme280Oversampling_t>(6); },
            },
        },
    };
    for (const BadCfgCase &tc : cases)
    {
        SCOPED_TRACE(tc.pName);
        embrDrvBme280Config_t cfg = validCfg;
        tc.mutate(cfg);
        EXPECT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_INVALID);
    }
    EXPECT_EQ(bus.transfers, 0);
}

TEST(
    DriverErrorsTest,
    Bme280MeasureAndCompensateGuardNullAndClampNegativePressure
)
{
    FakeBme280Bus               bus;
    embrDrvBme280Dev_t          dev{};
    const embrDrvBme280Config_t cfg = {
        .i2c       = bus.asHal(),
        .address7  = EMBR_DRV_BME280_ADDR_LOW,
        .osrsTemp  = EMBR_DRV_BME280_OSRS_1X,
        .osrsPress = EMBR_DRV_BME280_OSRS_1X,
        .osrsHum   = EMBR_DRV_BME280_OSRS_1X,
        .timeoutMs = 0U,
    };
    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);
    bus.transfers = 0;

    embrDrvBme280Reading_t reading = {
        .temperatureCentiC = -1234,
        .pressurePa        = 99999U,
        .humidityCentiPct  = 4321U,
    };
    EXPECT_EQ(embrDrvBme280Measure(nullptr, &reading), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvBme280Measure(&dev, nullptr), EMBR_HAL_INVALID);
    EXPECT_EQ(bus.transfers, 0);
    EXPECT_EQ(reading.temperatureCentiC, -1234);
    EXPECT_EQ(reading.pressurePa, 99999U);
    EXPECT_EQ(reading.humidityCentiPct, 4321U);

    // Bosch BME280 Datasheet Table 17 trimming coefficients.
    const embrDrvBme280Calib_t calib = {
        .digT1 = 27504U,
        .digT2 = 26435,
        .digT3 = -1000,
        .digP1 = 36477U,
        .digP2 = -10685,
        .digP3 = 3024,
        .digP4 = 2855,
        .digP5 = 140,
        .digP6 = -7,
        .digP7 = 15500,
        .digP8 = -14600,
        .digP9 = 6000,
        .digH1 = 75U,
        .digH2 = 360,
        .digH3 = 0U,
        .digH4 = 320,
        .digH5 = 50,
        .digH6 = 30,
    };

    embrDrvBme280Compensate(nullptr, 519888, 415148, 26000, &reading);
    EXPECT_EQ(reading.temperatureCentiC, -1234);
    EXPECT_EQ(reading.pressurePa, 99999U);
    embrDrvBme280Compensate(&calib, 519888, 415148, 26000, nullptr);

    // Saturated 20-bit pressure ADC yields a negative intermediate pressure
    // that must clamp to 0 Pa.
    embrDrvBme280Compensate(&calib, 519888, 0xFFFFF, 26000, &reading);
    EXPECT_EQ(reading.temperatureCentiC, 2508);
    EXPECT_EQ(reading.pressurePa, 0U);
}

/* ==== Encoder, Backlight and LED ========================================== */

TEST(
    DriverErrorsTest,
    EncoderRejectsNullFailingFactoriesAndZeroCapacityPoll
)
{
    FakeQuadTimer                  timer;
    const embrHalQuadTimerConfig_t timerHwCfg{};
    const embrHalGpioConfig_t      buttonHwCfg{};

    const embrDrvEncoderConfig_t validCfg = {
        .pTimerCfg        = nullptr,
        .pButtonCfg       = nullptr,
        .timer            = timer.asHal(),
        .button           = {},
        .countsPerDetent  = 4,
        .debounceMs       = 20U,
        .longPressMs      = 700U,
        .bButtonActiveLow = true,
        .bEnableLongPress = true,
    };

    embrDrvEncoderDev_t dev{};
    EXPECT_FALSE(embrDrvEncoderInit(nullptr, &validCfg));
    EXPECT_FALSE(timer.bStarted);
    EXPECT_FALSE(embrDrvEncoderInit(&dev, nullptr));

    auto timerFactoryCfg      = validCfg;
    timerFactoryCfg.timer     = embrHalQuadTimer_t{};
    timerFactoryCfg.pTimerCfg = &timerHwCfg;
    EXPECT_FALSE(embrDrvEncoderInit(&dev, &timerFactoryCfg));

    auto btnFactoryCfg       = validCfg;
    btnFactoryCfg.pButtonCfg = &buttonHwCfg;
    EXPECT_FALSE(embrDrvEncoderInit(&dev, &btnFactoryCfg));
    EXPECT_FALSE(timer.bStarted);

    ASSERT_TRUE(embrDrvEncoderInit(&dev, &validCfg));
    timer.count = 4U;

    std::array<embrDrvEncoderEvent_t, 2> events{};
    EXPECT_EQ(
        embrDrvEncoderPoll(nullptr, 10U, events.data(), events.size()), 0U
    );
    EXPECT_EQ(embrDrvEncoderPoll(&dev, 10U, nullptr, events.size()), 0U);
    EXPECT_EQ(embrDrvEncoderPoll(&dev, 10U, events.data(), 0U), 0U);

    // None of the rejected polls consumed the pending detent.
    ASSERT_EQ(embrDrvEncoderPoll(&dev, 10U, events.data(), events.size()), 1U);
    EXPECT_EQ(events[0].kind, EMBR_DRV_ENCODER_EVENT_ROTATE);
    EXPECT_EQ(events[0].delta, 1);
}

TEST(
    DriverErrorsTest,
    BacklightAndLedRejectNullAndFailingHardwareFactories
)
{
    FakePwm                        pwm;
    const embrHalPwmConfig_t       pwmHwCfg{};
    embrDrvBacklightDev_t          backlight{};
    const embrDrvBacklightConfig_t blCfg = {
        .pPwmCfg    = nullptr,
        .pwm        = pwm.asHal(),
        .initialPct = 50U,
        .bActiveLow = false,
    };
    EXPECT_FALSE(embrDrvBacklightInit(nullptr, &blCfg));
    EXPECT_FALSE(pwm.bStarted);
    EXPECT_EQ(pwm.setCalls, 0);
    EXPECT_FALSE(embrDrvBacklightInit(&backlight, nullptr));

    auto blFactoryCfg    = blCfg;
    blFactoryCfg.pwm     = embrHalPwm_t{};
    blFactoryCfg.pPwmCfg = &pwmHwCfg;
    EXPECT_FALSE(embrDrvBacklightInit(&backlight, &blFactoryCfg));
    EXPECT_EQ(embrDrvBacklightGet(&backlight), 0U);

    embrDrvBacklightSet(nullptr, 50U);
    EXPECT_EQ(embrDrvBacklightGet(nullptr), 0U);

    FakeGpio                  pin;
    const embrHalGpioConfig_t gpioHwCfg{};
    embrDrvLedDev_t           led{};
    const embrDrvLedConfig_t  ledCfg = {
        .pGpioCfg   = nullptr,
        .gpio       = pin.asHal(),
        .bActiveLow = false,
        .bInitialOn = true,
    };
    EXPECT_FALSE(embrDrvLedInit(nullptr, &ledCfg));
    EXPECT_TRUE(pin.writes.empty());
    EXPECT_FALSE(embrDrvLedInit(&led, nullptr));

    auto ledFactoryCfg     = ledCfg;
    ledFactoryCfg.gpio     = embrHalGpio_t{};
    ledFactoryCfg.pGpioCfg = &gpioHwCfg;
    EXPECT_FALSE(embrDrvLedInit(&led, &ledFactoryCfg));
    EXPECT_FALSE(embrDrvLedGet(&led));

    embrDrvLedSet(nullptr, true);
    EXPECT_FALSE(embrDrvLedGet(nullptr));
}

/* ==== Devices That Never Started ========================================== */

TEST(
    DriverErrorsTest,
    DevicesThatNeverStartedRefuseToWork
)
{
    const FakeOs  os(true);
    const uint8_t byte = 0x5AU;
    uint8_t       out  = 0U;

    embrDrvSerialUartDev_t uart{};
    EXPECT_FALSE(embrDrvSerialUartWrite(&uart, &byte, 1U));
    EXPECT_EQ(embrDrvSerialUartRead(&uart, &out, 1U), 0U);
    embrDrvSerialUartWriteStr(&uart, "hi");
    embrDrvSerialUartWritePollingStr(&uart, "hi");
    embrDrvSerialUartOnRxByteIsr(&uart, byte);
    EXPECT_EQ(embrDrvSerialUartRead(&uart, &out, 1U), 0U);

    const embrDrvSpiNor_t flash{};
    embrDrvSpiNorInfo_t   info{};
    EXPECT_EQ(embrDrvSpiNorGetInfo(&flash, &info), EMBR_HAL_INVALID);

    const embrDrvBme280Dev_t sensor{};
    embrDrvBme280Reading_t   reading{};
    EXPECT_EQ(embrDrvBme280Measure(&sensor, &reading), EMBR_HAL_INVALID);

    embrDrvEncoderDev_t                  encoder{};
    std::array<embrDrvEncoderEvent_t, 2> events{};
    EXPECT_EQ(
        embrDrvEncoderPoll(&encoder, 10U, events.data(), events.size()), 0U
    );

    embrDrvSt7789Dev_t                        display{};
    alignas(uint32_t) std::array<uint16_t, 2> pixels = {0x1234U, 0xABCDU};
    embrDrvSt7789FlushRect(&display, 0U, 0U, 1U, 0U, pixels.data());
    EXPECT_EQ(pixels[0], 0x1234U);

    embrDrvLedDev_t led{};
    embrDrvLedSet(&led, true);
    EXPECT_FALSE(embrDrvLedGet(&led));
    embrDrvBacklightDev_t backlight{};
    embrDrvBacklightSet(&backlight, 50U);
    EXPECT_EQ(embrDrvBacklightGet(&backlight), 0U);
}

TEST(
    DriverErrorsTest,
    UsbWritesNothingWhenThereIsNothingToWrite
)
{
    FakeUsbPcd            pcd;
    const FakeOs          os(true);
    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd.asHal());
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfig1);
    pcd.txLog.clear();
    const uint8_t byte = 0x5AU;
    EXPECT_FALSE(embrDrvSerialUsbWrite(&dev, &byte, 0U));
    EXPECT_TRUE(pcd.txLog.empty());
}
