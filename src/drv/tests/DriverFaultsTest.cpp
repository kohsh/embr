/**
 * @file DriverFaultsTest.cpp
 * @brief Unit tests of what Embr's drivers do when the hardware or the other
 *        side fails them (LED, backlight, encoder, ST7789, UART, USB CDC-ACM).
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/backlight/backlight.h>
#include <embr/drv/encoder/encoder.h>
#include <embr/drv/led/led.h>
#include <embr/drv/serial_uart/serial_uart.h>
#include <embr/drv/serial_usb/serial_usb.h>
#include <embr/drv/st7789/st7789.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/* ==== Internal Types ====================================================== */

namespace
{

using namespace embr::drv::test;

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

embrDrvSerialUsbConfig_t
usbConfig
(
    FakeUsbPcd &pcd
)
{
    return embrDrvSerialUsbConfig_t{
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .rxTask        = nullptr,
        .rxSignal      = 0U,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Embr",
        .pProduct      = "Embr Test Device",
        .pSerialPrefix = "VXD-",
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

/** @brief GET_DESCRIPTOR of a string, with room for the longest. */
constexpr std::array<uint8_t, 8>
getString
(
    uint8_t index
)
{
    return {0x80U, 0x06U, index, 0x03U, 0x09U, 0x04U, 0xFFU, 0x00U};
}

constexpr std::array<uint8_t, 8> kSetConfiguration1 = {
    0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
};

} // namespace

/* ==== Backlight, LED and Encoder ========================================== */

TEST(
    DriverFaultsTest,
    BacklightWhosePwmDoesNotStartStaysOutOfUse
)
{
    FakePwm pwm;
    pwm.bStartResult = false;

    embrDrvBacklightDev_t    dev{};
    embrDrvBacklightConfig_t cfg = {
        .pPwmCfg    = nullptr,
        .pwm        = pwm.asHal(),
        .initialPct = 50U,
        .bActiveLow = false,
    };
    EXPECT_FALSE(embrDrvBacklightInit(&dev, &cfg));
    const int setCalls = pwm.setCalls;
    embrDrvBacklightSet(&dev, 80U);
    EXPECT_EQ(pwm.setCalls, setCalls);

    pwm.bStartResult = true;
    ASSERT_TRUE(embrDrvBacklightInit(&dev, &cfg));
    embrDrvBacklightSet(&dev, 200U);
    EXPECT_EQ(embrDrvBacklightGet(&dev), 100U);
    EXPECT_EQ(pwm.lastDuty, EMBR_HAL_PWM_DUTY_FULL);

    cfg.pwm = embrHalPwm_t{};
    EXPECT_FALSE(embrDrvBacklightInit(&dev, &cfg)) << "there is no PWM";
}

TEST(
    DriverFaultsTest,
    LedWithoutAPinStaysOff
)
{
    embrDrvLedDev_t          dev{};
    const embrDrvLedConfig_t cfg = {
        .pGpioCfg   = nullptr,
        .gpio       = {},
        .bActiveLow = false,
        .bInitialOn = true,
    };
    EXPECT_FALSE(embrDrvLedInit(&dev, &cfg));
    embrDrvLedSet(&dev, true);
    EXPECT_FALSE(embrDrvLedGet(&dev));
}

TEST(
    DriverFaultsTest,
    EncoderWhoseTimerDoesNotStartReportsNothing
)
{
    FakeQuadTimer timer;
    timer.bStartResult = false;

    embrDrvEncoderDev_t    dev{};
    embrDrvEncoderConfig_t cfg = {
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
    std::array<embrDrvEncoderEvent_t, 4> events{};

    EXPECT_FALSE(embrDrvEncoderInit(&dev, &cfg));
    timer.count = 8U;
    EXPECT_EQ(embrDrvEncoderPoll(&dev, 10U, events.data(), events.size()), 0U);

    // And an encoder without a button turns all the same.
    timer.bStartResult = true;
    ASSERT_TRUE(embrDrvEncoderInit(&dev, &cfg));
    timer.count = 8U;
    ASSERT_EQ(embrDrvEncoderPoll(&dev, 10U, events.data(), events.size()), 1U);
    EXPECT_EQ(events[0].delta, 2);
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_EQ(
            embrDrvEncoderPoll(&dev, 700U, events.data(), events.size()), 0U
        );
    }

    cfg.timer = embrHalQuadTimer_t{};
    EXPECT_FALSE(embrDrvEncoderInit(&dev, &cfg)) << "there is no timer";
}

/** The button's event comes in the same poll as a turn, and there is room for one. */
TEST(
    DriverFaultsTest,
    EncoderWritesNoMoreEventsThanThereIsRoomFor
)
{
    for (const bool bLongPress : {false, true})
    {
        SCOPED_TRACE(bLongPress);
        FakeQuadTimer timer;
        FakeGpio      button;

        embrDrvEncoderDev_t          dev{};
        const embrDrvEncoderConfig_t cfg = {
            .pTimerCfg        = nullptr,
            .pButtonCfg       = nullptr,
            .timer            = timer.asHal(),
            .button           = button.asHal(),
            .countsPerDetent  = 4,
            .debounceMs       = 20U,
            .longPressMs      = 700U,
            .bButtonActiveLow = true,
            .bEnableLongPress = bLongPress,
        };
        ASSERT_TRUE(embrDrvEncoderInit(&dev, &cfg));

        std::array<embrDrvEncoderEvent_t, 2> events{};
        events[1].delta = 1234;
        const auto poll = [&](uint32_t dtMs)
        {
            return embrDrvEncoderPoll(&dev, dtMs, events.data(), 1U);
        };

        button.bLevel = false;
        EXPECT_EQ(poll(10U), 0U);
        EXPECT_EQ(poll(20U), 0U);
        if (!bLongPress)
        {
            button.bLevel = true;
            EXPECT_EQ(poll(10U), 0U);
        }

        timer.count = 4U;
        ASSERT_EQ(poll(700U), 1U);
        EXPECT_EQ(events[0].kind, EMBR_DRV_ENCODER_EVENT_ROTATE);
        EXPECT_EQ(events[1].delta, 1234);
    }
}

/* ==== ST7789 ============================================================== */

TEST(
    DriverFaultsTest,
    St7789InitNeedsItsBusAndCanDoWithoutItsPins
)
{
    FakeGpio     cs;
    FakeGpio     dc;
    FakeGpio     rst;
    FakeSpi      spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs const os(true);

    embrDrvSt7789Dev_t      lcd{};
    auto                    cfg = displayConfig(spi, cs, dc, rst);
    std::array<uint32_t, 1> pixels{0x12345678U};
    auto *const pPixels = reinterpret_cast<uint16_t *>(pixels.data());

    cfg.spi = embrHalSpi_t{};
    EXPECT_FALSE(embrDrvSt7789Init(&lcd, &cfg));
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pPixels);
    EXPECT_EQ(pixels[0], 0x12345678U);

    // A panel may have its chip select and reset tied to a level.
    cfg.spi = spi.asHal();
    cfg.cs  = embrHalGpio_t{};
    cfg.rst = embrHalGpio_t{};
    ASSERT_TRUE(embrDrvSt7789Init(&lcd, &cfg));
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pPixels);
    EXPECT_EQ(spi.transfers.back().bytes.size(), 4U);
}

TEST(
    DriverFaultsTest,
    St7789SendsAStripItselfWhenDmaDoesNotStart
)
{
    FakeGpio     cs;
    FakeGpio     dc;
    FakeGpio     rst;
    FakeSpi      spi{.pCs = &cs, .pDc = &dc, .bDmaOk = false, .transfers = {}};
    FakeOs const os(true);

    embrDrvSt7789Dev_t lcd{};
    const auto         cfg = displayConfig(spi, cs, dc, rst);
    ASSERT_TRUE(embrDrvSt7789Init(&lcd, &cfg));

    std::array<uint32_t, 1> pixels{0xABCD1234U};
    embrDrvSt7789FlushRect(
        &lcd, 0U, 0U, 1U, 0U, reinterpret_cast<uint16_t *>(pixels.data())
    );
    const auto &last = spi.transfers.back();
    EXPECT_FALSE(last.bViaDma);
    EXPECT_TRUE(last.bDcIsData);
    EXPECT_TRUE(last.bCsWasLow);
    EXPECT_EQ(last.bytes, std::vector<uint8_t>({0x12U, 0x34U, 0xABU, 0xCDU}));
    EXPECT_TRUE(cs.bLevel);
    EXPECT_FALSE(lcd.bDmaBusy);
    EXPECT_EQ(embrOsSemaphoreCount(&lcd.idle), 1U) << "the next may go at once";
}

/** The end of a DMA transfer never comes: the program must not freeze. */
TEST(
    DriverFaultsTest,
    St7789GoesOnAfterATransferThatNeverEnds
)
{
    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{.pCs = &cs, .pDc = &dc, .bDmaOk = true, .transfers = {}};
    FakeOs   os(true);

    embrDrvSt7789Dev_t lcd{};
    const auto         cfg = displayConfig(spi, cs, dc, rst);
    ASSERT_TRUE(embrDrvSt7789Init(&lcd, &cfg));

    std::array<uint32_t, 1> pixels{0xABCD1234U};
    auto *const pPixels = reinterpret_cast<uint16_t *>(pixels.data());
    int         waits   = 0;
    os.onWait           = [&]
    {
        ++waits;
    };
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pPixels);
    EXPECT_EQ(waits, 0);

    spi.transfers.clear();
    embrDrvSt7789FlushRect(&lcd, 0U, 0U, 1U, 0U, pPixels);
    EXPECT_EQ(waits, 1);
    EXPECT_EQ(spi.transfers.size(), 6U);

    embrDrvSt7789WaitIdle(&lcd);
    EXPECT_EQ(waits, 2);
    EXPECT_FALSE(lcd.bDmaBusy);
}

/* ==== UART ================================================================ */

TEST(
    DriverFaultsTest,
    UartWhoseInterruptDoesNotStartStaysOutOfUse
)
{
    FakeUart hw;
    hw.bRxIrqOk = false;
    FakeOs const os;

    embrDrvSerialUartDev_t dev{};
    auto                   cfg = uartConfig(hw.asHal());
    EXPECT_FALSE(embrDrvSerialUartInit(&dev, &cfg));

    const uint8_t byte = 0x55U;
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    embrDrvSerialUartWriteStr(&dev, "x");
    embrDrvSerialUartWritePollingStr(&dev, "x");
    EXPECT_TRUE(hw.blockingTx.empty());
    embrDrvSerialUartOnRxByteIsr(&dev, byte);
    uint8_t out = 0U;
    EXPECT_EQ(embrDrvSerialUartRead(&dev, &out, 1U), 0U);

    cfg.uart = embrHalUart_t{};
    EXPECT_FALSE(embrDrvSerialUartInit(&dev, &cfg)) << "there is no UART";
}

TEST(
    DriverFaultsTest,
    UartWriteReportsATransmitterThatStops
)
{
    FakeUart hw;
    FakeOs   os(true);

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(hw.asHal());
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));

    // One byte of three goes out.
    const std::array<uint8_t, 3> first{0x01U, 0x02U, 0x03U};
    os.onWait = [&]
    {
        embrDrvSerialUartOnTxEmptyIsr(&dev);
    };
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, first.data(), first.size()));
    EXPECT_FALSE(hw.bTxIrqEnabled);
    EXPECT_EQ(hw.isrTx, std::vector<uint8_t>({0x01U}));

    // A late interrupt sends nothing more of it, and isn't taken for the end
    // of the next write.
    embrDrvSerialUartOnTxEmptyIsr(&dev);
    EXPECT_EQ(hw.isrTx.size(), 1U);
    os.onWait = nullptr;
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, first.data(), first.size()));

    hw.isrTx.clear();
    const std::array<uint8_t, 2> second{0x0AU, 0x0BU};
    os.onWait = [&]
    {
        while (hw.bTxIrqEnabled)
        {
            embrDrvSerialUartOnTxEmptyIsr(&dev);
        }
    };
    EXPECT_TRUE(embrDrvSerialUartWrite(&dev, second.data(), second.size()));
    EXPECT_EQ(hw.isrTx, std::vector<uint8_t>({0x0AU, 0x0BU}));
}

TEST(
    DriverFaultsTest,
    UartWriteGivesUpOnALineThatStaysTaken
)
{
    FakeUart     hw;
    FakeOs const os(true);

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(hw.asHal());
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));

    const uint8_t byte = 0x55U;
    ASSERT_EQ(embrOsMutexLock(&dev.txMutex, 0U), EMBR_OS_OK);
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    EXPECT_FALSE(hw.bTxIrqEnabled);
    EXPECT_EQ(embrOsMutexUnlock(&dev.txMutex), EMBR_OS_OK);
}

/** Without the interrupt, or before the kernel runs, the UART sends by polling. */
TEST(
    DriverFaultsTest,
    UartWriteReportsAFailedPollingWrite
)
{
    FakeUart     hw;
    FakeOs const os(true);

    auto uart         = hw.asHal();
    auto withoutTxIrq = *uart.pOps;
    uart.pOps         = &withoutTxIrq;

    withoutTxIrq.setTxIrq = nullptr;

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(uart);
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));

    const uint8_t byte = 0x55U;
    EXPECT_TRUE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    EXPECT_EQ(hw.blockingTx, std::vector<uint8_t>({0x55U}));
    hw.bBlockingOk = false;
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, &byte, 1U));

    withoutTxIrq.transmitBlocking = nullptr;
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, &byte, 1U));
    embrDrvSerialUartWritePollingStr(&dev, "x");
    EXPECT_EQ(hw.blockingTx.size(), 1U);
}

TEST(
    DriverFaultsTest,
    UartWriteTakesAtMostItsBufferAndStringsGoInPieces
)
{
    FakeUart     hw;
    FakeOs const os;

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(hw.asHal());
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));

    std::string text;
    for (size_t i = 0U; i < EMBR_DRV_SERIAL_UART_TX_BUF_SIZE + 5U; ++i)
    {
        text.push_back(static_cast<char>('a' + (i % 26U)));
    }
    const std::vector<uint8_t> bytes(text.begin(), text.end());
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, bytes.data(), bytes.size()));
    EXPECT_FALSE(embrDrvSerialUartWrite(&dev, bytes.data(), 0U));
    EXPECT_TRUE(hw.blockingTx.empty());

    embrDrvSerialUartWriteStr(&dev, text.c_str());
    EXPECT_EQ(hw.blockingTx, bytes);
}

TEST(
    DriverFaultsTest,
    UartKeepsTheOldestBytesWhenNobodyReads
)
{
    FakeUart     hw;
    FakeOs const os;

    embrDrvSerialUartDev_t dev{};
    const auto             cfg = uartConfig(hw.asHal());
    ASSERT_TRUE(embrDrvSerialUartInit(&dev, &cfg));

    constexpr size_t     kSize = EMBR_DRV_SERIAL_UART_RX_RING_SIZE;
    std::vector<uint8_t> expected;
    for (size_t i = 0U; i < kSize + 10U; ++i)
    {
        const auto byte = static_cast<uint8_t>(i % 251U);
        embrDrvSerialUartOnRxByteIsr(&dev, byte);
        if (i < kSize)
        {
            expected.push_back(byte);
        }
    }

    std::vector<uint8_t> out(kSize + 10U);
    ASSERT_EQ(embrDrvSerialUartRead(&dev, out.data(), out.size()), kSize);
    out.resize(kSize);
    EXPECT_EQ(out, expected);

    embrDrvSerialUartOnRxByteIsr(&dev, 0x77U);
    ASSERT_EQ(embrDrvSerialUartRead(&dev, out.data(), out.size()), 1U);
    EXPECT_EQ(out[0], 0x77U);
}

/* ==== USB CDC-ACM ========================================================= */

TEST(
    DriverFaultsTest,
    UsbInitReportsAPortThatDoesNotStart
)
{
    FakeUsbPcd pcd;
    pcd.bStartResult = false;
    FakeOs const os;

    embrDrvSerialUsbDev_t dev{};
    auto                  cfg = usbConfig(pcd);
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &cfg));
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));

    cfg.pcd = embrHalUsbPcd_t{};
    EXPECT_FALSE(embrDrvSerialUsbInit(&dev, &cfg)) << "there is no port";
}

TEST(
    DriverFaultsTest,
    UsbWriteReportsAPacketThatIsNotTaken
)
{
    FakeUsbPcd pcd;
    FakeOs     os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd);
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));

    const std::vector<uint8_t> packet(EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT, 7U);
    const auto                 write = [&]
    {
        return embrDrvSerialUsbWrite(&dev, packet.data(), packet.size());
    };
    EXPECT_FALSE(write()) << "no host yet";
    usbSetup(dev, kSetConfiguration1);

    // 1. The port refuses it.
    pcd.bTransmitOk = false;
    EXPECT_FALSE(write());
    pcd.bTransmitOk = true;
    pcd.txLog.clear();

    // 2. The host doesn't fetch it: that write ends, and the next one waits
    //    for the packet to go rather than overwrite it.
    EXPECT_FALSE(write());
    EXPECT_EQ(pcd.txLog.size(), 1U);
    EXPECT_FALSE(write());
    EXPECT_EQ(pcd.txLog.size(), 1U);

    // 3. The host is back. Each packet of 64 bytes needs an empty one after it.
    os.onWait = [&]
    {
        embrDrvSerialUsbOnDataInIsr(&dev, 1U);
        embrDrvSerialUsbOnDataInIsr(&dev, 1U);
    };
    EXPECT_TRUE(write());
    ASSERT_EQ(pcd.txLog.size(), 4U);
    EXPECT_TRUE(pcd.txLog[1].data.empty());
    EXPECT_EQ(pcd.txLog[2].data, packet);
    EXPECT_TRUE(pcd.txLog[3].data.empty());

    // 4. Another task keeps the port.
    ASSERT_EQ(embrOsMutexLock(&dev.txMutex, 0U), EMBR_OS_OK);
    EXPECT_FALSE(write());
    EXPECT_EQ(embrOsMutexUnlock(&dev.txMutex), EMBR_OS_OK);

    // 5. More than the buffer takes, or nothing.
    const std::vector<uint8_t> large(EMBR_DRV_SERIAL_USB_TX_BUF_SIZE + 1U);
    EXPECT_FALSE(embrDrvSerialUsbWrite(&dev, large.data(), large.size()));
    EXPECT_FALSE(embrDrvSerialUsbWrite(&dev, large.data(), 0U));
    EXPECT_EQ(pcd.txLog.size(), 4U);
}

TEST(
    DriverFaultsTest,
    UsbKeepsTheOldestBytesWhenNobodyReads
)
{
    FakeUsbPcd   pcd;
    FakeOs const os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd);
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfiguration1);

    constexpr size_t     kPacket = EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT;
    constexpr size_t     kSize   = EMBR_DRV_SERIAL_USB_RX_RING_SIZE;
    std::vector<uint8_t> expected;
    uint8_t              next = 0U;
    pcd.lastRxCount           = kPacket + 1U; // More than a packet holds
    for (size_t packet = 0U; packet < (kSize / kPacket) + 1U; ++packet)
    {
        ASSERT_NE(pcd.pArmedRxBuf, nullptr);
        ASSERT_EQ(pcd.armedRxMax, kPacket);
        for (size_t i = 0U; i < kPacket; ++i)
        {
            pcd.pArmedRxBuf[i] = next;
            if (expected.size() < kSize)
            {
                expected.push_back(next);
            }
            next = static_cast<uint8_t>((next + 1U) % 251U);
        }
        pcd.pArmedRxBuf = nullptr;
        embrDrvSerialUsbOnDataOutIsr(&dev, 1U);
    }
    EXPECT_NE(pcd.pArmedRxBuf, nullptr) << "the host could send no more";

    std::vector<uint8_t> out(kSize + kPacket);
    ASSERT_EQ(embrDrvSerialUsbRead(&dev, out.data(), out.size()), kSize);
    out.resize(kSize);
    EXPECT_EQ(out, expected);
}

TEST(
    DriverFaultsTest,
    UsbStringsOfAnyLengthMakeValidDescriptors
)
{
    FakeUsbPcd   pcd;
    FakeOs const os(true);

    // 31 characters make 64 bytes: a full packet, and less than the host asked
    // for, so an empty one has to end it.
    const std::string     exact(31U, 'm');
    const std::string     tooLong(300U, 'p');
    embrDrvSerialUsbDev_t dev{};
    auto                  cfg = usbConfig(pcd);
    cfg.pManufacturer         = exact.c_str();
    cfg.pProduct              = tooLong.c_str();
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));

    const auto fetch = [&](uint8_t index)
    {
        pcd.txLog.clear();
        usbSetup(dev, getString(index));
        std::vector<uint8_t> desc;
        size_t               seen = 0U;
        while (seen < pcd.txLog.size())
        {
            const auto &data = pcd.txLog[seen++].data;
            desc.insert(desc.end(), data.begin(), data.end());
            embrDrvSerialUsbOnDataInIsr(&dev, 0U);
        }
        return desc;
    };

    EXPECT_EQ(fetch(0U), std::vector<uint8_t>({0x04U, 0x03U, 0x09U, 0x04U}));

    const auto manufacturer = fetch(1U);
    ASSERT_EQ(manufacturer.size(), 64U);
    EXPECT_EQ(manufacturer[0], 64U);
    ASSERT_EQ(pcd.txLog.size(), 2U);
    EXPECT_TRUE(pcd.txLog[1].data.empty());

    const auto product = fetch(2U);
    ASSERT_GT(product.size(), 64U);
    EXPECT_EQ(product[0], product.size());
    EXPECT_EQ(product[1], 0x03U);
    EXPECT_EQ(product[product.size() - 2U], 'p');

    pcd.stalledEps.clear();
    usbSetup(dev, getString(4U));
    EXPECT_EQ(pcd.stalledEps, std::vector<uint8_t>({0x80U, 0x00U}));
}

TEST(
    DriverFaultsTest,
    UsbSetConfigurationOnlyTakesTheOneThereIs
)
{
    FakeUsbPcd   pcd;
    FakeOs const os(true);

    embrDrvSerialUsbDev_t dev{};
    const auto            cfg = usbConfig(pcd);
    ASSERT_TRUE(embrDrvSerialUsbInit(&dev, &cfg));
    usbSetup(dev, kSetConfiguration1);
    (void)embrDrvSerialUsbTakeEvents(&dev);

    auto request = kSetConfiguration1;
    request[2]   = 2U;
    usbSetup(dev, request);
    EXPECT_EQ(pcd.stalledEps, std::vector<uint8_t>({0x80U, 0x00U}));
    EXPECT_TRUE(embrDrvSerialUsbIsReady(&dev)) << "as before";

    request[2] = 0U;
    usbSetup(dev, request);
    EXPECT_FALSE(embrDrvSerialUsbIsReady(&dev));
    EXPECT_EQ(
        embrDrvSerialUsbTakeEvents(&dev), EMBR_DRV_SERIAL_USB_EVENT_DISCONNECTED
    );
}
