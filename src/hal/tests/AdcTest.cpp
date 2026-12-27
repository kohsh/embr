/**
 * @file AdcTest.cpp
 * @brief `embr/hal/adc.h` on the engine that the chips run (`irq/adc_engine.c`), its
 *        arithmetic, and each chip's table of pins. The races are SpiTest.cpp's: both
 *        are `irq/async_op.c`.
 */

/* ==== Application Includes ================================================ */
#include "FakeChip.h"

extern "C"
{
#include "irq/adc_engine.h"
}
#include "espidf/adc_pins.h"
#include "rp2350/adc_pins.h"
#include "stm32f4/stm32_adc_pins.h"
#include "stm32g4/stm32_adc_pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/adc.h>
#include <embr/hal/system.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace
{

/** @brief The time in ms, which only conversions take. */
uint32_t nowMs = 0U;

} // namespace

/** @brief The tick that the engine measures by, on that time. */
uint32_t
embrHalSystemGetTickMs()
{
    return nowMs;
}

namespace
{

/* ==== Helpers ============================================================= */

constexpr embrHalPin_t
stm32Pin
(
    uint8_t port,
    uint8_t num
)
{
    return EMBR_HAL_PIN_MAKE(port, num, 0U);
}

/** @brief An ADC on the engine that the chips run; its converter is an array. */
class FakeAdc
{
  public:
    explicit FakeAdc(
        uint8_t                 pins,
        embrHalAdcDoneFn_t      doneCb   = nullptr,
        void                   *pDoneCtx = nullptr,
        const embrHalIrqPort_t &irq      = embr::hal::test::kOneCore
    )
    : raw(pins, 0U), m_port(kPort)
    {
        m_port.pIrq = &irq;
        embrHalAdcConfig_t config{};
        config.pinCount = pins;
        config.doneCb   = doneCb;
        config.pDoneCtx = pDoneCtx;
        embrHalAdcEngineBind(&obj, &engine, &m_port, this, &config);
    }

    /** @brief The batch gets to its end, and the interrupt comes. */
    void complete(
        embrHalStatus_t status = EMBR_HAL_OK
    )
    {
        batchStatus = status;
        embrHalAdcEngineInterrupt(&engine);
    }

    embrHalAdcObj_t    obj{};
    embrHalAdcEngine_t engine{};
    /** What each pin of the config measures: 12 bits. */
    std::vector<uint16_t> raw;
    uint32_t              msPerConversion = 0U;
    int                   starts          = 0;
    bool                  bRunning        = false;
    embrHalStatus_t       batchStatus     = EMBR_HAL_OK;

  private:
    static FakeAdc &self(
        void *pHw
    )
    {
        return *static_cast<FakeAdc *>(pHw);
    }

    static embrHalStatus_t convert(
        void     *pHw,
        uint8_t   index,
        uint16_t *pRaw,
        uint32_t  timeoutMs
    )
    {
        const FakeAdc &adc = self(pHw);
        if (adc.msPerConversion > timeoutMs)
        {
            nowMs += timeoutMs;
            return EMBR_HAL_TIMEOUT;
        }
        nowMs += adc.msPerConversion;
        *pRaw  = adc.raw.at(index);
        return EMBR_HAL_OK;
    }

    static bool start(
        void     *pHw,
        uint16_t *pRaw,
        uint32_t  samples
    )
    {
        FakeAdc &adc = self(pHw);
        adc.starts++;
        adc.bRunning = true;
        // In the hardware's order, as the chip would store them.
        for (uint32_t i = 0U; i < samples; ++i)
        {
            pRaw[i] = adc.raw.at(adc.engine.order[i % adc.raw.size()]);
        }
        return true;
    }

    static bool isOver(
        void            *pHw,
        embrHalStatus_t *pStatus
    )
    {
        FakeAdc &adc = self(pHw);
        *pStatus     = adc.batchStatus;
        return std::exchange(adc.bRunning, false);
    }

    static void stop(
        void *pHw
    )
    {
        self(pHw).bRunning = false;
    }

    static constexpr embrHalAdcPort_t kPort = {
        .pIrq        = nullptr,
        .convert     = &FakeAdc::convert,
        .start       = &FakeAdc::start,
        .isOver      = &FakeAdc::isOver,
        .stop        = &FakeAdc::stop,
        .fullScaleMv = 3300U,
    };

    embrHalAdcPort_t m_port;
};

/** @brief What the other core does right after this one has given the lock back. */
std::function<void()> onUnlock;

constexpr embrHalIrqPort_t kInterleaved = {
    .lock = [] { return embr::hal::test::kOneCore.lock(); },
    .unlock =
        [](uint32_t state)
    {
        embr::hal::test::kOneCore.unlock(state);
        if (const auto other = std::exchange(onUnlock, nullptr); other)
        {
            other();
        }
    },
    .core = embr::hal::test::kOneCore.core,
};

} // namespace

/* ==== Unit Tests: Scaling & Sample Time =================================== */

TEST(
    HalAdcTest,
    ScalingReachesBothEndsAndIsMonotonicForEveryWidth
)
{
    for (const uint8_t bits : {
             uint8_t{1U},
             uint8_t{8U},
             uint8_t{10U},
             uint8_t{12U},
             uint8_t{14U},
             uint8_t{16U},
         })
    {
        SCOPED_TRACE(static_cast<int>(bits));
        const uint32_t maxRaw = (UINT32_C(1) << bits) - 1U;
        EXPECT_EQ(embrHalAdcScale(0U, bits), 0U);
        EXPECT_EQ(embrHalAdcScale(maxRaw, bits), EMBR_HAL_ADC_FULL_SCALE);
        EXPECT_EQ(embrHalAdcScale(maxRaw + 5U, bits), EMBR_HAL_ADC_FULL_SCALE)
            << "clamps above full scale";

        uint16_t prev = 0U;
        for (uint32_t raw = 0U; raw <= maxRaw; ++raw)
        {
            const uint16_t scaled = embrHalAdcScale(raw, bits);
            ASSERT_GE(scaled, prev);
            prev = scaled;
        }
    }
    EXPECT_EQ(embrHalAdcScale(123U, 0U), 0U);
    EXPECT_EQ(embrHalAdcScale(0U, 24U), 0U);
    EXPECT_EQ(embrHalAdcScale(0xFFFFFFU, 24U), EMBR_HAL_ADC_FULL_SCALE);
}

TEST(
    HalAdcTest,
    MillivoltConversionReachesZeroAndReference
)
{
    for (const uint32_t vref : {1800U, 3000U, 3300U, 5000U})
    {
        EXPECT_EQ(embrHalAdcScaleToMillivolts(0U, vref), 0U);
        EXPECT_EQ(
            embrHalAdcScaleToMillivolts(EMBR_HAL_ADC_FULL_SCALE, vref), vref
        );
        const uint32_t half = vref / 2U;
        EXPECT_NEAR(embrHalAdcScaleToMillivolts(0x8000U, vref), half, 1U);
    }
}

TEST(
    HalAdcTest,
    SampleTimePickerMeetsOrExceedsRequestedNanoseconds
)
{
    // STM32F411 sample cycles in half-ADCCLK ticks: 3, 15, 28, 56, 84, 112, 144, 480.
    static constexpr uint16_t kF4Half[] = {
        6U, 30U, 56U, 112U, 168U, 224U, 288U, 960U,
    };
    // At 24 MHz ADCCLK: 3 cycles = 125 ns, 15 = 625 ns, 28 = 1166.7 ns.
    EXPECT_EQ(embrHalAdcPickSampleIndex(24000000U, 0U, kF4Half, 8U), 0U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(24000000U, 125U, kF4Half, 8U), 0U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(24000000U, 126U, kF4Half, 8U), 1U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(24000000U, 1000U, kF4Half, 8U), 2U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(24000000U, 50000U, kF4Half, 8U), 7U)
        << "clamps to longest";

    // STM32G474 sample cycles in half-ADCCLK ticks: 2.5, 6.5, 12.5, 24.5, 47.5, 92.5, 247.5, 640.5.
    static constexpr uint16_t kG4Half[] = {
        5U, 13U, 25U, 49U, 95U, 185U, 495U, 1281U,
    };
    // At 42.5 MHz ADCCLK: 2.5 cycles = 58.8 ns, 6.5 = 152.9 ns, 12.5 = 294.1 ns.
    EXPECT_EQ(embrHalAdcPickSampleIndex(42500000U, 50U, kG4Half, 8U), 0U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(42500000U, 100U, kG4Half, 8U), 1U);
    EXPECT_EQ(embrHalAdcPickSampleIndex(42500000U, 200U, kG4Half, 8U), 2U);
}

/* ==== Unit Tests: Pin-to-Channel Tables =================================== */

TEST(
    HalAdcTest,
    Stm32F411PinTableAcceptsOnlyValidAdc1Pins
)
{
    uint8_t ch = 0xFFU;
    for (uint8_t p = 0U; p <= 7U; ++p)
    {
        ASSERT_TRUE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(0U, p), &ch));
        EXPECT_EQ(ch, p);
    }
    ASSERT_TRUE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(1U, 0U), &ch));
    EXPECT_EQ(ch, 8U);
    ASSERT_TRUE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(1U, 1U), &ch));
    EXPECT_EQ(ch, 9U);
    for (uint8_t p = 0U; p <= 5U; ++p)
    {
        ASSERT_TRUE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(2U, p), &ch));
        EXPECT_EQ(ch, 10U + p);
    }

    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(0U, 8U), &ch));
    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(1U, 2U), &ch));
    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(2U, 13U), &ch));
    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(2U, stm32Pin(0U, 0U), &ch))
        << "F411 has ADC1 only";
    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(1U, EMBR_HAL_PIN_NONE, &ch));
    EXPECT_FALSE(embrHalStm32F4AdcPinToChannel(1U, stm32Pin(0U, 0U), nullptr));
}

TEST(
    HalAdcTest,
    Stm32G474PinTableDistinguishesAdc1AndAdc2
)
{
    uint8_t ch = 0xFFU;
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(0U, 0U), &ch));
    EXPECT_EQ(ch, 1U);
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(0U, 3U), &ch));
    EXPECT_EQ(ch, 4U);
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(1U, 0U), &ch));
    EXPECT_EQ(ch, 15U);
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(1U, 1U), &ch));
    EXPECT_EQ(ch, 12U);
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(1U, 14U), &ch));
    EXPECT_EQ(ch, 5U);

    // PA6/PA7 belong to ADC2, not ADC1.
    EXPECT_FALSE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(0U, 6U), &ch));
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(2U, stm32Pin(0U, 6U), &ch));
    EXPECT_EQ(ch, 3U);
    ASSERT_TRUE(embrHalStm32G4AdcPinToChannel(2U, stm32Pin(0U, 4U), &ch));
    EXPECT_EQ(ch, 17U);

    EXPECT_FALSE(embrHalStm32G4AdcPinToChannel(1U, stm32Pin(2U, 6U), &ch));
    EXPECT_FALSE(embrHalStm32G4AdcPinToChannel(0U, stm32Pin(0U, 0U), &ch));
    EXPECT_FALSE(embrHalStm32G4AdcPinToChannel(1U, EMBR_HAL_PIN_NONE, &ch));
}

TEST(
    HalAdcTest,
    Rp2350AndEsp32PinTablesRejectNonAdcPins
)
{
    uint8_t ch = 0xFFU;
    // RP2350A: unit 0, GP26..GP29 -> ch 0..3.
    for (uint8_t gpio = 26U; gpio <= 29U; ++gpio)
    {
        ASSERT_TRUE(embrHalRp2350AdcPinToChannel(0U, EMBR_HAL_PIN(gpio), &ch));
        EXPECT_EQ(ch, gpio - 26U);
    }
    EXPECT_FALSE(embrHalRp2350AdcPinToChannel(0U, EMBR_HAL_PIN(25U), &ch));
    EXPECT_FALSE(embrHalRp2350AdcPinToChannel(0U, EMBR_HAL_PIN(30U), &ch));
    EXPECT_FALSE(embrHalRp2350AdcPinToChannel(1U, EMBR_HAL_PIN(26U), &ch));

    // ESP32-P4: unit 1 GPIO16..23 -> ch 0..7; unit 2 GPIO49..54 -> ch 0..5.
    for (uint8_t gpio = 16U; gpio <= 23U; ++gpio)
    {
        ASSERT_TRUE(embrHalEsp32P4AdcPinToChannel(1U, EMBR_HAL_PIN(gpio), &ch));
        EXPECT_EQ(ch, gpio - 16U);
    }
    ASSERT_TRUE(embrHalEsp32P4AdcPinToChannel(2U, EMBR_HAL_PIN(49U), &ch));
    EXPECT_EQ(ch, 0U);
    EXPECT_FALSE(embrHalEsp32P4AdcPinToChannel(1U, EMBR_HAL_PIN(15U), &ch));
    EXPECT_FALSE(embrHalEsp32P4AdcPinToChannel(1U, EMBR_HAL_PIN(49U), &ch));
    EXPECT_FALSE(embrHalEsp32P4AdcPinToChannel(2U, EMBR_HAL_PIN(55U), &ch));

    // ESP32-S3: unit 1 GPIO1..10 -> ch 0..9; unit 2 GPIO11..20 -> ch 0..9.
    for (uint8_t gpio = 1U; gpio <= 10U; ++gpio)
    {
        ASSERT_TRUE(embrHalEsp32S3AdcPinToChannel(1U, EMBR_HAL_PIN(gpio), &ch));
        EXPECT_EQ(ch, gpio - 1U);
    }
    ASSERT_TRUE(embrHalEsp32S3AdcPinToChannel(2U, EMBR_HAL_PIN(20U), &ch));
    EXPECT_EQ(ch, 9U);
    EXPECT_FALSE(embrHalEsp32S3AdcPinToChannel(1U, EMBR_HAL_PIN(0U), &ch));
    EXPECT_FALSE(embrHalEsp32S3AdcPinToChannel(1U, EMBR_HAL_PIN(11U), &ch));
    EXPECT_FALSE(embrHalEsp32S3AdcPinToChannel(2U, EMBR_HAL_PIN(21U), &ch));
}

/* ==== Contract Tests ====================================================== */

TEST(
    HalAdcTest,
    WrapperRejectsInvalidArgumentsAndUninitializedObject
)
{
    const embrHalAdcObj_t uninit{};
    uint16_t              val = 0U;
    EXPECT_EQ(embrHalAdcRead(&uninit.iface, 0U, &val, 10U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalAdcScan(&uninit.iface, &val, 10U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalAdcStart(&uninit.iface, &val, 1U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalAdcToMillivolts(&uninit.iface, 0xFFFFU), 0U);
    embrHalAdcCancel(&uninit.iface);
    embrHalAdcCancel(nullptr);

    FakeAdc const fake(3U);
    EXPECT_EQ(embrHalAdcRead(&fake.obj.iface, 3U, &val, 10U), EMBR_HAL_INVALID)
        << "index out of range";
    EXPECT_EQ(
        embrHalAdcRead(&fake.obj.iface, 0U, nullptr, 10U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrHalAdcScan(&fake.obj.iface, nullptr, 10U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalAdcStart(&fake.obj.iface, &val, 0U), EMBR_HAL_INVALID);
    EXPECT_EQ(
        embrHalAdcStart(&fake.obj.iface, &val, 0x60000000U), EMBR_HAL_INVALID
    ) << "scans * pinCount overflows uint32_t";
}

TEST(
    HalAdcTest,
    ReadAndScanGive16Bits
)
{
    FakeAdc adc(3U);
    adc.raw = {0U, 2048U, 4095U};

    uint16_t one = 1U;
    ASSERT_EQ(embrHalAdcRead(&adc.obj.iface, 2U, &one, 10U), EMBR_HAL_OK);
    EXPECT_EQ(one, 65535U);
    EXPECT_EQ(embrHalAdcToMillivolts(&adc.obj.iface, one), 3300U);
    std::array<uint16_t, 3> all{};
    ASSERT_EQ(embrHalAdcScan(&adc.obj.iface, all.data(), 10U), EMBR_HAL_OK);
    EXPECT_EQ(all, (std::array<uint16_t, 3>{0U, 32776U, 65535U}));
}

/** For the bug where each pin of a scan gets the whole time. */
TEST(
    HalAdcTest,
    AScansTimeIsForAllPins
)
{
    FakeAdc adc(3U);
    adc.msPerConversion = 4U;
    std::array<uint16_t, 3> all{};
    EXPECT_EQ(embrHalAdcScan(&adc.obj.iface, all.data(), 12U), EMBR_HAL_OK);
    const uint32_t start = nowMs;
    EXPECT_EQ(
        embrHalAdcScan(&adc.obj.iface, all.data(), 11U), EMBR_HAL_TIMEOUT
    );
    EXPECT_EQ(nowMs - start, 11U);
    EXPECT_EQ(
        embrHalAdcScan(&adc.obj.iface, all.data(), EMBR_HAL_WAIT_FOREVER),
        EMBR_HAL_OK
    );
}

/** The RP2350 converts in the order of its channels, whatever the config's is. */
TEST(
    HalAdcTest,
    ABatchComesInTheConfigsOrder
)
{
    struct Done
    {
        int             calls = 0;
        embrHalStatus_t last  = EMBR_HAL_INVALID;
    } done;
    FakeAdc adc(
        3U,
        [](void *pCtx, embrHalStatus_t status)
        {
            auto *pDone = static_cast<Done *>(pCtx);
            pDone->calls++;
            pDone->last = status;
        },
        &done
    );
    adc.raw             = {4095U, 0U, 2048U};
    adc.engine.order[0] = 2U;
    adc.engine.order[1] = 0U;
    adc.engine.order[2] = 1U;

    std::array<uint16_t, 6> values{};
    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, values.data(), 2U), EMBR_HAL_OK);
    uint16_t one = 0U;
    EXPECT_EQ(embrHalAdcRead(&adc.obj.iface, 0U, &one, 1U), EMBR_HAL_BUSY);
    EXPECT_EQ(
        embrHalAdcStart(&adc.obj.iface, values.data(), 2U), EMBR_HAL_BUSY
    );
    adc.complete();
    EXPECT_EQ(done.calls, 1);
    EXPECT_EQ(done.last, EMBR_HAL_OK);
    EXPECT_EQ(
        values,
        (std::array<uint16_t, 6>{65535U, 0U, 32776U, 65535U, 0U, 32776U})
    );

    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, values.data(), 2U), EMBR_HAL_OK);
    adc.complete(EMBR_HAL_ERROR);
    EXPECT_EQ(done.last, EMBR_HAL_ERROR);

    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, values.data(), 2U), EMBR_HAL_OK);
    embrHalAdcCancel(&adc.obj.iface);
    EXPECT_FALSE(adc.bRunning);
    adc.complete();
    EXPECT_EQ(done.calls, 2) << "called after the cancel";
    EXPECT_EQ(embrHalAdcRead(&adc.obj.iface, 0U, &one, 1U), EMBR_HAL_OK);
}

/** For the bug where the next batch's buffer is finished in place of the last one's. */
TEST(
    HalAdcTest,
    TheCallbackMayStartTheNextBatch
)
{
    struct Chain
    {
        FakeAdc                *pAdc  = nullptr;
        int                     calls = 0;
        std::array<uint16_t, 2> second{};
    } chain;
    FakeAdc adc(
        2U,
        [](void *pCtx, embrHalStatus_t)
        {
            auto *pChain = static_cast<Chain *>(pCtx);
            if (++pChain->calls == 1)
            {
                pChain->pAdc->raw = {2048U, 0U};
                EXPECT_EQ(
                    embrHalAdcStart(
                        &pChain->pAdc->obj.iface, pChain->second.data(), 1U
                    ),
                    EMBR_HAL_OK
                );
            }
        },
        &chain
    );
    chain.pAdc = &adc;
    adc.raw    = {4095U, 4095U};
    std::array<uint16_t, 2> first{};
    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, first.data(), 1U), EMBR_HAL_OK);
    adc.complete();
    EXPECT_EQ(first, (std::array<uint16_t, 2>{65535U, 65535U}));
    EXPECT_EQ(adc.starts, 2);
    adc.complete();
    EXPECT_EQ(chain.calls, 2);
    EXPECT_EQ(chain.second, (std::array<uint16_t, 2>{32776U, 0U}));
}

/** For the bug where values of a batch that failed look like good ones. */
TEST(
    HalAdcTest,
    AFailedBatchIsLeftAsItIs
)
{
    embrHalStatus_t status = EMBR_HAL_OK;
    FakeAdc         adc(
        2U, [](void *pCtx, embrHalStatus_t result)
        { *static_cast<embrHalStatus_t *>(pCtx) = result; }, &status
    );
    adc.raw = {1U, 4095U};
    std::vector<uint16_t> values(4U);
    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, values.data(), 2U), EMBR_HAL_OK);
    adc.complete(EMBR_HAL_ERROR);
    EXPECT_EQ(status, EMBR_HAL_ERROR);
    EXPECT_EQ(values, (std::vector<uint16_t>{1U, 4095U, 1U, 4095U}));
}

/** For the bug where the next batch, from the other core, is finished in this one's place. */
TEST(
    HalAdcTest,
    TheOtherCoreMayStartTheNextBatchBeforeTheCallback
)
{
    FakeAdc adc(1U, nullptr, nullptr, kInterleaved);
    adc.raw = {4095U};
    std::vector<uint16_t> first(3U);
    std::vector<uint16_t> second(2U);
    ASSERT_EQ(embrHalAdcStart(&adc.obj.iface, first.data(), 3U), EMBR_HAL_OK);
    embrHalStatus_t started = EMBR_HAL_ERROR;
    onUnlock                = [&]
    {
        started = embrHalAdcStart(&adc.obj.iface, second.data(), 2U);
    };
    adc.complete();
    EXPECT_EQ(started, EMBR_HAL_OK);
    EXPECT_EQ(first, std::vector<uint16_t>(3U, EMBR_HAL_ADC_FULL_SCALE));
    EXPECT_EQ(second, std::vector<uint16_t>(2U, 4095U)) << "not over yet";
    adc.complete();
    EXPECT_EQ(second, std::vector<uint16_t>(2U, EMBR_HAL_ADC_FULL_SCALE));
}
