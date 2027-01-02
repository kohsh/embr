/**
 * @file HostHalStubTest.cpp
 * @brief Unit tests for `embr::hal_host` (the `*_stub.c` files in `src/hal/host/`).
 *
 * Each host HAL factory and peripheral stub fails cleanly on the host so
 * drivers link everywhere while host tests inject fake HAL objects.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/adc.h>
#include <embr/hal/can.h>
#include <embr/hal/dac.h>
#include <embr/hal/flash.h>
#include <embr/hal/gpio.h>
#include <embr/hal/gpio_irq.h>
#include <embr/hal/i2c.h>
#include <embr/hal/pin.h>
#include <embr/hal/pwm.h>
#include <embr/hal/quad_timer.h>
#include <embr/hal/rng.h>
#include <embr/hal/sleep.h>
#include <embr/hal/spi.h>
#include <embr/hal/system.h>
#include <embr/hal/timer.h>
#include <embr/hal/uart.h>
#include <embr/hal/usb_pcd.h>
#include <embr/hal/watchdog.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>

namespace
{

/* ==== Helpers ============================================================= */

constexpr embrHalPin_t
samplePin
(
    uint8_t port,
    uint8_t num
)
{
    return EMBR_HAL_PIN_MAKE(port, num, 0U);
}

void
noopCallback
(
    void * /*pCtx*/
)
{
}

bool
alwaysOver
(
    void * /*pCtx*/
)
{
    return true;
}

bool
neverOver
(
    void * /*pCtx*/
)
{
    return false;
}

struct PollCounter
{
    int calls      = 0;
    int wakeAtCall = 2;
};

bool
overAfterCalls
(
    void *pCtx
)
{
    auto *pCounter = static_cast<PollCounter *>(pCtx);
    ++pCounter->calls;
    return pCounter->calls >= pCounter->wakeAtCall;
}

/* ==== adc_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    AdcCreateFails
)
{
    embrHalAdcObj_t    obj{};
    const embrHalPin_t pin = samplePin(0U, 0U);
    embrHalAdcConfig_t cfg{};
    cfg.unit     = 1U;
    cfg.pPins    = &pin;
    cfg.pinCount = 1U;
    cfg.sampleNs = 1000U;
    cfg.irqPrio  = 5U;

    EXPECT_FALSE(embrHalAdcCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    AdcIrqHandlerIsNoOp
)
{
    embrHalAdcObj_t obj{};
    embrHalAdcIrqHandler(&obj);
    embrHalAdcIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    AdcDmaIrqHandlerIsNoOp
)
{
    embrHalAdcObj_t obj{};
    embrHalAdcDmaIrqHandler(&obj);
    embrHalAdcDmaIrqHandler(nullptr);
}

/* ==== can_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    CanCreateFails
)
{
    embrHalCanObj_t    obj{};
    embrHalCanConfig_t cfg{};
    cfg.unit    = 0U;
    cfg.bitrate = 500000U;
    cfg.pinTx   = samplePin(0U, 12U);
    cfg.pinRx   = samplePin(0U, 11U);
    cfg.mode    = EMBR_HAL_CAN_MODE_NORMAL;
    cfg.irqPrio = 5U;

    EXPECT_FALSE(embrHalCanCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    CanIrqHandlerIsNoOp
)
{
    embrHalCanObj_t obj{};
    embrHalCanIrqHandler(&obj);
    embrHalCanIrqHandler(nullptr);
}

/* ==== dac_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    DacCreateFails
)
{
    embrHalDacObj_t    obj{};
    embrHalDacConfig_t cfg{};
    cfg.pin     = samplePin(0U, 4U);
    cfg.irqPrio = 5U;

    EXPECT_FALSE(embrHalDacCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    DacDmaIrqHandlerIsNoOp
)
{
    embrHalDacObj_t obj{};
    embrHalDacDmaIrqHandler(&obj);
    embrHalDacDmaIrqHandler(nullptr);
}

/* ==== gpio_irq_stub.c ===================================================== */

TEST(
    HostHalStubTest,
    GpioIrqEnableReturnsUnsupported
)
{
    embrHalGpioObj_t             obj{};
    const embrHalGpioIrqConfig_t cfg{
        .edge     = EMBR_HAL_GPIO_EDGE_RISING,
        .irqPrio  = 5U,
        .callback = noopCallback,
        .pCtx     = nullptr,
    };

    EXPECT_EQ(embrHalGpioIrqEnable(&obj, &cfg), EMBR_HAL_UNSUPPORTED);
}

TEST(
    HostHalStubTest,
    GpioIrqDisableIsNoOp
)
{
    embrHalGpioObj_t obj{};
    embrHalGpioIrqDisable(&obj);
    embrHalGpioIrqDisable(nullptr);
}

TEST(
    HostHalStubTest,
    GpioIrqHandlerIsNoOp
)
{
    embrHalGpioIrqHandler();
}

/* ==== host_hal_stub.c ===================================================== */

TEST(
    HostHalStubTest,
    GpioCreateFails
)
{
    embrHalGpioObj_t    obj{};
    embrHalGpioConfig_t cfg{};
    cfg.pin   = samplePin(0U, 5U);
    cfg.mode  = EMBR_HAL_GPIO_MODE_OUTPUT_PP;
    cfg.pull  = EMBR_HAL_GPIO_PULL_NONE;
    cfg.speed = EMBR_HAL_GPIO_SPEED_LOW;

    EXPECT_FALSE(embrHalGpioCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    PwmCreateFails
)
{
    embrHalPwmObj_t    obj{};
    embrHalPwmConfig_t cfg{};
    cfg.unit        = 2U;
    cfg.channel     = EMBR_HAL_PWM_CH_1;
    cfg.pin         = samplePin(0U, 0U);
    cfg.frequencyHz = 1000U;

    EXPECT_FALSE(embrHalPwmCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    QuadTimerCreateFails
)
{
    embrHalQuadTimerObj_t    obj{};
    embrHalQuadTimerConfig_t cfg{};
    cfg.unit = 3U;
    cfg.pinA = samplePin(0U, 6U);
    cfg.pinB = samplePin(0U, 7U);

    EXPECT_FALSE(embrHalQuadTimerCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    SpiCreateFails
)
{
    embrHalSpiObj_t    obj{};
    embrHalSpiConfig_t cfg{};
    cfg.spi     = EMBR_HAL_SPI_1;
    cfg.maxHz   = 1000000U;
    cfg.mode    = EMBR_HAL_SPI_MODE_0;
    cfg.pinSck  = samplePin(0U, 5U);
    cfg.pinMosi = samplePin(0U, 7U);
    cfg.pinMiso = samplePin(0U, 6U);
    cfg.irqPrio = 5U;

    EXPECT_FALSE(embrHalSpiCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    SpiDmaTxIrqHandlerIsNoOp
)
{
    embrHalSpiObj_t obj{};
    embrHalSpiDmaTxIrqHandler(&obj);
    embrHalSpiDmaTxIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    SpiIrqHandlerIsNoOp
)
{
    embrHalSpiObj_t obj{};
    embrHalSpiIrqHandler(&obj);
    embrHalSpiIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    UartCreateFails
)
{
    embrHalUartObj_t    obj{};
    embrHalUartConfig_t cfg{};
    cfg.uart     = EMBR_HAL_UART_1;
    cfg.baudrate = 115200U;
    cfg.pinTx    = samplePin(0U, 9U);
    cfg.pinRx    = samplePin(0U, 10U);
    cfg.irqPrio  = 5U;

    EXPECT_FALSE(embrHalUartCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    UartIrqHandlerIsNoOp
)
{
    embrHalUartObj_t obj{};
    embrHalUartIrqHandler(&obj);
    embrHalUartIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    UsbPcdCreateFails
)
{
    embrHalUsbPcdObj_t    obj{};
    embrHalUsbPcdConfig_t cfg{};
    cfg.usb     = EMBR_HAL_USB_OTG_FS;
    cfg.pinDm   = samplePin(0U, 11U);
    cfg.pinDp   = samplePin(0U, 12U);
    cfg.irqPrio = 5U;

    EXPECT_FALSE(embrHalUsbPcdCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    UsbPcdIrqHandlerIsNoOp
)
{
    embrHalUsbPcdObj_t obj{};
    embrHalUsbPcdIrqHandler(&obj);
    embrHalUsbPcdIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    FlashCreateFails
)
{
    embrHalFlashObj_t    obj{};
    embrHalFlashConfig_t cfg{};
    cfg.start     = 0U;
    cfg.sizeBytes = 4096U;

    EXPECT_FALSE(embrHalFlashCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    WatchdogMaxMsReturnsZero
)
{
    EXPECT_EQ(embrHalWatchdogMaxMs(), 0U);
}

TEST(
    HostHalStubTest,
    WatchdogStartReturnsUnsupported
)
{
    EXPECT_EQ(embrHalWatchdogStart(1000U), EMBR_HAL_UNSUPPORTED);
}

TEST(
    HostHalStubTest,
    WatchdogKickIsNoOp
)
{
    embrHalWatchdogKick();
}

/* ==== i2c_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    I2cCreateFails
)
{
    embrHalI2cObj_t    obj{};
    embrHalI2cConfig_t cfg{};
    cfg.unit    = 1U;
    cfg.maxHz   = EMBR_HAL_I2C_STD_MAX_HZ;
    cfg.pinScl  = samplePin(1U, 6U);
    cfg.pinSda  = samplePin(1U, 7U);
    cfg.irqPrio = 5U;

    EXPECT_FALSE(embrHalI2cCreate(&obj, &cfg));
    EXPECT_EQ(obj.iface.pOps, nullptr);
}

TEST(
    HostHalStubTest,
    I2cIrqHandlerIsNoOp
)
{
    embrHalI2cObj_t obj{};
    embrHalI2cIrqHandler(&obj);
    embrHalI2cIrqHandler(nullptr);
}

/* ==== rng_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    RngFillReturnsUnsupportedAndLeavesBufferUnchanged
)
{
    std::array<uint8_t, 8> buf{};
    buf.fill(0xA5U);

    EXPECT_EQ(
        embrHalRngFill(buf.data(), buf.size(), 100U), EMBR_HAL_UNSUPPORTED
    );
    for (const uint8_t byte : buf)
    {
        EXPECT_EQ(byte, 0xA5U);
    }
}

// As on a chip without a generator, the answer comes before any look at the
// arguments (embr/hal/rng.h): a null buffer or a length of 0 changes nothing.
TEST(
    HostHalStubTest,
    RngFillReturnsUnsupportedWhateverTheArguments
)
{
    std::array<uint8_t, 4> buf{};
    EXPECT_EQ(embrHalRngFill(buf.data(), 0U, 100U), EMBR_HAL_UNSUPPORTED);
    EXPECT_EQ(embrHalRngFill(nullptr, buf.size(), 100U), EMBR_HAL_UNSUPPORTED);
    EXPECT_EQ(
        embrHalRngFill(nullptr, 0U, EMBR_HAL_WAIT_FOREVER), EMBR_HAL_UNSUPPORTED
    );
}

/* ==== sleep_stub.c (via embrHalSleepUntil) ================================ */

TEST(
    HostHalStubTest,
    SleepUntilReturnsOkWhenAlreadyOver
)
{
    EXPECT_EQ(embrHalSleepUntil(alwaysOver, nullptr, 100U), EMBR_HAL_OK);
}

TEST(
    HostHalStubTest,
    SleepUntilPollsUntilOver
)
{
    PollCounter counter{};
    EXPECT_EQ(embrHalSleepUntil(overAfterCalls, &counter, 500U), EMBR_HAL_OK);
    EXPECT_EQ(counter.calls, 2);
}

TEST(
    HostHalStubTest,
    SleepUntilTimesOutWhenNeverOver
)
{
    EXPECT_EQ(embrHalSleepUntil(neverOver, nullptr, 2U), EMBR_HAL_TIMEOUT);
}

TEST(
    HostHalStubTest,
    SleepUntilNullCallbackReturnsInvalid
)
{
    EXPECT_EQ(embrHalSleepUntil(nullptr, nullptr, 10U), EMBR_HAL_INVALID);
}

/* ==== spi_stub.c ========================================================== */

TEST(
    HostHalStubTest,
    SpiDmaRxIrqHandlerIsNoOp
)
{
    embrHalSpiObj_t obj{};
    embrHalSpiDmaRxIrqHandler(&obj);
    embrHalSpiDmaRxIrqHandler(nullptr);
}

/* ==== system_stub.c ======================================================= */

TEST(
    HostHalStubTest,
    SystemGetTickMsAdvancesAcrossDelay
)
{
    const uint32_t before = embrHalSystemGetTickMs();
    embrHalSystemDelayMs(2U);
    const uint32_t after = embrHalSystemGetTickMs();

    EXPECT_GE(after - before, 2U);
}

TEST(
    HostHalStubTest,
    SystemDelayMsAcceptsZeroAndPositiveMs
)
{
    embrHalSystemDelayMs(0U);
    const uint32_t start = embrHalSystemGetTickMs();
    embrHalSystemDelayMs(3U);
    const uint32_t elapsed = embrHalSystemGetTickMs() - start;

    EXPECT_GE(elapsed, 3U);
}

/* ==== timer_stub.c ======================================================== */

TEST(
    HostHalStubTest,
    ClockStartFails
)
{
    embrHalClockSource_t src{};
    src.unit    = 2U;
    src.irqPrio = 5U;

    EXPECT_FALSE(embrHalClockStart(&src));
}

TEST(
    HostHalStubTest,
    ClockUsReturnsZero
)
{
    EXPECT_EQ(embrHalClockUs(), 0U);
}

TEST(
    HostHalStubTest,
    ClockDelayUsIsNoOp
)
{
    embrHalClockDelayUs(10U);
}

TEST(
    HostHalStubTest,
    TimerInitSetsCallbackAndClearsState
)
{
    embrHalTimer_t sentinel{};
    embrHalTimer_t timer{};
    timer.pNext    = &sentinel;
    timer.dueUs    = 999U;
    timer.periodUs = 123U;
    timer.bQueued  = true;

    int ctx = 42;
    embrHalTimerInit(&timer, noopCallback, &ctx);

    EXPECT_EQ(timer.callback, noopCallback);
    EXPECT_EQ(timer.pCtx, &ctx);
    EXPECT_EQ(timer.pNext, nullptr);
    EXPECT_EQ(timer.dueUs, 0U);
    EXPECT_EQ(timer.periodUs, 0U);
    EXPECT_FALSE(timer.bQueued);

    // Null timer pointer must not crash.
    embrHalTimerInit(nullptr, noopCallback, nullptr);
}

TEST(
    HostHalStubTest,
    TimerStartOnceReturnsUnsupported
)
{
    embrHalTimer_t timer{};
    embrHalTimerInit(&timer, noopCallback, nullptr);

    EXPECT_EQ(embrHalTimerStartOnce(&timer, 100U), EMBR_HAL_UNSUPPORTED);
}

TEST(
    HostHalStubTest,
    TimerStartPeriodicReturnsUnsupported
)
{
    embrHalTimer_t timer{};
    embrHalTimerInit(&timer, noopCallback, nullptr);

    EXPECT_EQ(
        embrHalTimerStartPeriodic(&timer, EMBR_HAL_TIMER_MIN_PERIOD_US),
        EMBR_HAL_UNSUPPORTED
    );
}

TEST(
    HostHalStubTest,
    TimerStopIsNoOp
)
{
    embrHalTimer_t timer{};
    embrHalTimerStop(&timer);
    embrHalTimerStop(nullptr);
}

TEST(
    HostHalStubTest,
    TimerIsRunningReturnsFalse
)
{
    const embrHalTimer_t timer{};
    EXPECT_FALSE(embrHalTimerIsRunning(&timer));
    EXPECT_FALSE(embrHalTimerIsRunning(nullptr));
}

TEST(
    HostHalStubTest,
    ClockIrqHandlerIsNoOp
)
{
    embrHalClockIrqHandler();
}

/* ==== uart_dma_stub.c ===================================================== */

TEST(
    HostHalStubTest,
    UartDmaTxIrqHandlerIsNoOp
)
{
    embrHalUartObj_t obj{};
    embrHalUartDmaTxIrqHandler(&obj);
    embrHalUartDmaTxIrqHandler(nullptr);
}

TEST(
    HostHalStubTest,
    UartDmaRxIrqHandlerIsNoOp
)
{
    embrHalUartObj_t obj{};
    embrHalUartDmaRxIrqHandler(&obj);
    embrHalUartDmaRxIrqHandler(nullptr);
}

} // namespace
