/**
 * @file Bme280Test.cpp
 * @brief Unit tests for `embr::drv_bme280` with a fake I2C bus and the Bosch
 *        BME280 datasheet's worked example (Table 17 / §4.2.3).
 */

/* ==== Library Includes ==================================================== */
#include <embr/drv/bme280/bme280.h>
#include <embr/hal/system.h>
#include <embr/sim/test_support/FaultPlan.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstdint>
#include <cstring>

namespace
{

/* ==== Time ================================================================ */

/** @brief The time in us, which passes only while the bus is busy. */
uint64_t g_nowUs = 0U; // NOLINT(readability-identifier-naming)

/** @brief A transfer of a few bytes at 1 MHz, the fastest there is. */
constexpr uint64_t kTransferUs = 40U;

} // namespace

/** @brief The tick that the driver measures by, on that time. */
uint32_t
embrHalSystemGetTickMs()
{
    return static_cast<uint32_t>(g_nowUs / 1000U);
}

namespace
{

using embr::test_support::FaultPlan;

/** @brief A bus error that the driver never makes itself. */
constexpr embrHalStatus_t kBusError = EMBR_HAL_NACK;

/* ==== Internal Types ====================================================== */

/** @brief Register-level fake BME280 attached to a fake embrHalI2c_t bus. */
struct FakeBme280I2c
{
    std::array<uint8_t, 256> regs{};
    uint8_t                  address7       = EMBR_DRV_BME280_ADDR_LOW;
    uint8_t                  pendingCtrlHum = 0U;
    uint8_t                  activeCtrlHum  = 0U;
    uint8_t                  lastCtrlMeas   = 0U;
    int                      resetCount     = 0;
    uint64_t                 updatedAtUs    = 0U;
    uint64_t                 measuredAtUs   = 0U;
    /** Never done if set. */
    bool      bStuck         = false;
    int       forcedTriggers = 0;
    FaultPlan faults;

    FakeBme280I2c()
    {
        regs[0xD0U] = EMBR_DRV_BME280_CHIP_ID;
        loadDatasheetExample();
    }

    void loadDatasheetExample()
    {
        // Bosch BME280 Datasheet §4.2.3 / Table 17 trimming coefficients.
        putU16Le(0x88U, 27504U); // dig_T1
        putS16Le(0x8AU, 26435);  // dig_T2
        putS16Le(0x8CU, -1000);  // dig_T3
        putU16Le(0x8EU, 36477U); // dig_P1
        putS16Le(0x90U, -10685); // dig_P2
        putS16Le(0x92U, 3024);   // dig_P3
        putS16Le(0x94U, 2855);   // dig_P4
        putS16Le(0x96U, 140);    // dig_P5
        putS16Le(0x98U, -7);     // dig_P6
        putS16Le(0x9AU, 15500);  // dig_P7
        putS16Le(0x9CU, -14600); // dig_P8
        putS16Le(0x9EU, 6000);   // dig_P9
        regs[0xA1U] = 75U;       // dig_H1
        putS16Le(0xE1U, 360);    // dig_H2
        regs[0xE3U] = 0U;        // dig_H3
        // dig_H4 = 320 (0x140), dig_H5 = -50 (0xFCE -> 12-bit 0xFCE)
        setH4H5(320, -50);
        regs[0xE7U] = 30U; // dig_H6

        // Raw ADC from Table 17: adc_T = 519888, adc_P = 415148, adc_H = 26000.
        setRawAdc(519888, 415148, 26000);
    }

    void putU16Le(
        uint8_t  reg,
        uint16_t val
    )
    {
        regs[reg] = static_cast<uint8_t>(val & 0xFFU);
        regs[static_cast<uint8_t>(reg + 1U)] = static_cast<uint8_t>(val >> 8U);
    }

    void putS16Le(
        uint8_t reg,
        int16_t val
    )
    {
        putU16Le(reg, static_cast<uint16_t>(val));
    }

    void setH4H5(
        int16_t h4,
        int16_t h5
    )
    {
        const uint16_t u4 = static_cast<uint16_t>(h4) & 0x0FFFU;
        const uint16_t u5 = static_cast<uint16_t>(h5) & 0x0FFFU;
        regs[0xE4U]       = static_cast<uint8_t>(u4 >> 4U);
        regs[0xE5U] = static_cast<uint8_t>((u4 & 0x0FU) | ((u5 & 0x0FU) << 4U));
        regs[0xE6U] = static_cast<uint8_t>(u5 >> 4U);
    }

    void setRawAdc(
        uint32_t adcT,
        uint32_t adcP,
        uint16_t adcH
    )
    {
        regs[0xF7U] = static_cast<uint8_t>((adcP >> 12U) & 0xFFU);
        regs[0xF8U] = static_cast<uint8_t>((adcP >> 4U) & 0xFFU);
        regs[0xF9U] = static_cast<uint8_t>((adcP & 0x0FU) << 4U);
        regs[0xFAU] = static_cast<uint8_t>((adcT >> 12U) & 0xFFU);
        regs[0xFBU] = static_cast<uint8_t>((adcT >> 4U) & 0xFFU);
        regs[0xFCU] = static_cast<uint8_t>((adcT & 0x0FU) << 4U);
        regs[0xFDU] =
            static_cast<uint8_t>((static_cast<uint32_t>(adcH) >> 8U) & 0xFFU);
        regs[0xFEU] = static_cast<uint8_t>(adcH & 0xFFU);
    }

    embrHalI2c_t iface()
    {
        static const embrHalI2cOps_t kOps = {
            .transfer = &FakeBme280I2c::transfer,
            .start    = nullptr,
            .cancel   = nullptr,
        };
        embrHalI2c_t out{};
        out.pOps = &kOps;
        out.pCtx = this;
        return out;
    }

    /** @brief The longest a measurement takes (datasheet, Appendix 9.1). */
    [[nodiscard]] uint64_t measureUs() const
    {
        const auto samples = [](unsigned setting)
        {
            return setting == 0U ? 0U : 1U << (setting - 1U);
        };
        return 1250U + (2U * 575U) +
               (2300U *
                (samples(static_cast<uint32_t>(lastCtrlMeas) >> 5U) +
                 samples((static_cast<uint32_t>(lastCtrlMeas) >> 2U) & 7U) +
                 samples(activeCtrlHum)));
    }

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
        (void)timeoutMs;
        g_nowUs     += kTransferUs;
        auto *pSelf  = static_cast<FakeBme280I2c *>(pCtx);
        if (const auto error = pSelf->faults.next("transfer"))
        {
            return static_cast<embrHalStatus_t>(*error);
        }
        if (addr != pSelf->address7)
        {
            return EMBR_HAL_NACK;
        }

        // Write register pairs when rxLen == 0.
        if (rxLen == 0U && txLen >= 2U)
        {
            for (uint16_t i = 0U; (i + 1U) < txLen;
                 i          = static_cast<uint16_t>(i + 2U))
            {
                const uint8_t reg = pTx[i];
                const uint8_t val = pTx[i + 1U];
                if (reg == 0xE0U && val == 0xB6U)
                {
                    pSelf->resetCount++;
                    pSelf->updatedAtUs    = g_nowUs + 2000U;
                    pSelf->pendingCtrlHum = 0U;
                    pSelf->activeCtrlHum  = 0U;
                }
                else if (reg == 0xF2U)
                {
                    pSelf->pendingCtrlHum = val & 0x07U;
                    pSelf->regs[reg]      = pSelf->pendingCtrlHum;
                }
                else if (reg == 0xF4U)
                {
                    pSelf->activeCtrlHum = pSelf->pendingCtrlHum;
                    pSelf->lastCtrlMeas  = val;
                    pSelf->regs[reg]     = val;
                    if ((val & 0x03U) == 0x01U || (val & 0x03U) == 0x02U)
                    {
                        pSelf->forcedTriggers++;
                        pSelf->measuredAtUs = g_nowUs + pSelf->measureUs();
                    }
                }
                else
                {
                    pSelf->regs[reg] = val;
                }
            }
            return EMBR_HAL_OK;
        }

        // Write register pointer then burst read.
        if (txLen == 1U && rxLen > 0U)
        {
            const uint8_t startReg = pTx[0];
            for (uint16_t i = 0U; i < rxLen; ++i)
            {
                const auto reg = static_cast<uint8_t>(startReg + i);
                if (reg == 0xF3U)
                {
                    uint8_t st = 0U;
                    if (g_nowUs < pSelf->updatedAtUs)
                    {
                        st |= 0x01U;
                    }
                    if (g_nowUs < pSelf->measuredAtUs || pSelf->bStuck)
                    {
                        st |= 0x08U;
                    }
                    pRx[i] = st;
                }
                else
                {
                    pRx[i] = pSelf->regs[reg];
                }
            }
            return EMBR_HAL_OK;
        }
        return EMBR_HAL_OK;
    }
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    DrvBme280Test,
    DatasheetWorkedExampleCompensatesExactValues
)
{
    // Bosch BME280 Datasheet §4.2.3 / Table 17 worked example.
    const embrDrvBme280Calib_t kCalib = {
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

    embrDrvBme280Reading_t reading{};
    embrDrvBme280Compensate(&kCalib, 519888, 415148, 26000, &reading);
    EXPECT_EQ(reading.temperatureCentiC, 2508);  // 25.08 deg C
    EXPECT_EQ(reading.pressurePa, 100653U);      // 1006.53 hPa
    EXPECT_LE(reading.humidityCentiPct, 10000U); // valid %RH range
    EXPECT_GT(reading.humidityCentiPct, 0U);

    // Zero digP1 must not divide by zero.
    embrDrvBme280Calib_t zeroP1 = kCalib;
    zeroP1.digP1                = 0U;
    embrDrvBme280Compensate(&zeroP1, 519888, 415148, 26000, &reading);
    EXPECT_EQ(reading.pressurePa, 0U);

    // Extreme humidity inputs clamp cleanly to [0, 10000].
    embrDrvBme280Compensate(&kCalib, 519888, 415148, 0, &reading);
    EXPECT_EQ(reading.humidityCentiPct, 0U);
    embrDrvBme280Compensate(&kCalib, 519888, 415148, 65535, &reading);
    EXPECT_EQ(reading.humidityCentiPct, 10000U);
}

TEST(
    DrvBme280Test,
    InitChecksIdReadsCalibrationAndMeasuresInForcedMode
)
{
    FakeBme280I2c         fake;
    embrDrvBme280Dev_t    dev{};
    embrDrvBme280Config_t cfg{};
    cfg.i2c       = fake.iface();
    cfg.address7  = EMBR_DRV_BME280_ADDR_LOW;
    cfg.osrsTemp  = EMBR_DRV_BME280_OSRS_2X;
    cfg.osrsPress = EMBR_DRV_BME280_OSRS_4X;
    cfg.osrsHum   = EMBR_DRV_BME280_OSRS_1X;
    cfg.timeoutMs = 50U;

    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);
    EXPECT_EQ(fake.resetCount, 1);
    EXPECT_GE(g_nowUs, fake.updatedAtUs);
    EXPECT_EQ(fake.activeCtrlHum, EMBR_DRV_BME280_OSRS_1X);
    EXPECT_EQ(dev.calib.digT1, 27504U);
    EXPECT_EQ(dev.calib.digH4, 320);
    EXPECT_EQ(dev.calib.digH5, -50);

    embrDrvBme280Reading_t out{};
    ASSERT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_OK);
    EXPECT_EQ(fake.forcedTriggers, 1);
    EXPECT_GE(g_nowUs, fake.measuredAtUs);
    EXPECT_EQ(
        fake.lastCtrlMeas, static_cast<uint8_t>((2U << 5U) | (3U << 2U) | 1U)
    );
    EXPECT_EQ(out.temperatureCentiC, 2508);
    EXPECT_EQ(out.pressurePa, 100653U);
}

TEST(
    DrvBme280Test,
    RejectsWrongChipIdBadArgsAndMissingDevice
)
{
    FakeBme280I2c         fake;
    embrDrvBme280Dev_t    dev{};
    embrDrvBme280Config_t cfg{};
    cfg.i2c       = fake.iface();
    cfg.address7  = EMBR_DRV_BME280_ADDR_LOW;
    cfg.osrsTemp  = EMBR_DRV_BME280_OSRS_1X;
    cfg.osrsPress = EMBR_DRV_BME280_OSRS_1X;
    cfg.osrsHum   = EMBR_DRV_BME280_OSRS_1X;

    // Invalid address.
    cfg.address7 = 0x50U;
    EXPECT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_INVALID);

    // Wrong address (NACK).
    cfg.address7 = EMBR_DRV_BME280_ADDR_HIGH;
    EXPECT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_NACK);

    // Wrong chip ID (e.g. BMP280 0x58).
    cfg.address7     = EMBR_DRV_BME280_ADDR_LOW;
    fake.regs[0xD0U] = 0x58U;
    EXPECT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_ERROR);

    // Measure before init returns INVALID.
    embrDrvBme280Reading_t out{};
    EXPECT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_INVALID);
}

/**
 * For the bug where the driver counts polls and not time: at the highest
 * oversampling a measurement takes 113 ms, thousands of polls on a fast bus.
 */
TEST(
    DrvBme280Test,
    WaitsAsLongAsTheSlowestMeasurementTakes
)
{
    FakeBme280I2c         fake;
    embrDrvBme280Dev_t    dev{};
    embrDrvBme280Config_t cfg{};
    cfg.i2c       = fake.iface();
    cfg.address7  = EMBR_DRV_BME280_ADDR_LOW;
    cfg.osrsTemp  = EMBR_DRV_BME280_OSRS_16X;
    cfg.osrsPress = EMBR_DRV_BME280_OSRS_16X;
    cfg.osrsHum   = EMBR_DRV_BME280_OSRS_16X;
    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);

    embrDrvBme280Reading_t out{};
    uint64_t               start = g_nowUs;
    EXPECT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_OK);
    EXPECT_GE(g_nowUs - start, 112800U);
    EXPECT_EQ(out.temperatureCentiC, 2508);

    // A sensor that never ends is given up soon after.
    fake.bStuck = true;
    start       = g_nowUs;
    EXPECT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_TIMEOUT);
    EXPECT_LE(g_nowUs - start, 120000U);
}

/** Each transfer of each function fails once. */
TEST(
    DrvBme280Test,
    ReportsABusErrorInAnyTransferAndWorksAgainAfterIt
)
{
    FakeBme280I2c         fake;
    embrDrvBme280Config_t cfg{};
    cfg.i2c       = fake.iface();
    cfg.address7  = EMBR_DRV_BME280_ADDR_LOW;
    cfg.osrsTemp  = EMBR_DRV_BME280_OSRS_1X;
    cfg.osrsPress = EMBR_DRV_BME280_OSRS_1X;
    cfg.osrsHum   = EMBR_DRV_BME280_OSRS_1X;

    embrDrvBme280Dev_t dev{};
    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);
    const size_t initCalls = fake.faults.calls("transfer");
    for (size_t call = 1U; call <= initCalls; ++call)
    {
        fake.faults.reset();
        fake.faults.failCall("transfer", call, kBusError);
        embrDrvBme280Dev_t     failed{};
        embrDrvBme280Reading_t out{};
        EXPECT_EQ(embrDrvBme280Init(&failed, &cfg), kBusError) << call;
        EXPECT_EQ(embrDrvBme280Measure(&failed, &out), EMBR_HAL_INVALID)
            << call;
    }

    fake.faults.reset();
    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);
    fake.faults.reset();
    embrDrvBme280Reading_t out{};
    ASSERT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_OK);
    const size_t measureCalls = fake.faults.calls("transfer");
    for (size_t call = 1U; call <= measureCalls; ++call)
    {
        fake.faults.reset();
        fake.faults.failCall("transfer", call, kBusError);
        EXPECT_EQ(embrDrvBme280Measure(&dev, &out), kBusError) << call;
        EXPECT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_OK) << call;
    }
}

TEST(
    DrvBme280Test,
    ReadsZeroForAMeasurementThatIsOff
)
{
    FakeBme280I2c         fake;
    embrDrvBme280Dev_t    dev{};
    embrDrvBme280Config_t cfg{};
    cfg.i2c      = fake.iface();
    cfg.address7 = EMBR_DRV_BME280_ADDR_LOW;
    cfg.osrsTemp = EMBR_DRV_BME280_OSRS_1X;
    ASSERT_EQ(embrDrvBme280Init(&dev, &cfg), EMBR_HAL_OK);

    // What the sensor gives for a channel that it skips.
    fake.setRawAdc(519888U, 0x80000U, 0x8000U);
    embrDrvBme280Reading_t out{};
    ASSERT_EQ(embrDrvBme280Measure(&dev, &out), EMBR_HAL_OK);
    EXPECT_EQ(out.temperatureCentiC, 2508);
    EXPECT_EQ(out.pressurePa, 0U);
    EXPECT_EQ(out.humidityCentiPct, 0U);
}
