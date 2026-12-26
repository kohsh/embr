/**
 * @file bme280.c
 * @brief Portable Bosch BME280 driver implementation (integer compensation
 *        formulas per BME280 Datasheet §4.2.3, forced mode, no globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/drv/bme280/bme280.h>
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define BME280_REG_CALIB_00  (0x88U)
#define BME280_CALIB_00_LEN  (26U) /* 0x88..0xA1 (T1..T3, P1..P9, res, H1) */
#define BME280_REG_ID        (0xD0U)
#define BME280_REG_RESET     (0xE0U)
#define BME280_REG_CALIB_26  (0xE1U)
#define BME280_CALIB_26_LEN  (7U) /* 0xE1..0xE7 (H2..H6) */
#define BME280_REG_CTRL_HUM  (0xF2U)
#define BME280_REG_STATUS    (0xF3U)
#define BME280_REG_CTRL_MEAS (0xF4U)
#define BME280_REG_CONFIG    (0xF5U)
#define BME280_REG_DATA      (0xF7U)
#define BME280_DATA_LEN      (8U) /* 0xF7..0xFE */

#define BME280_RESET_CMD        (0xB6U)
#define BME280_STATUS_IM_UPDATE (0x01U)
#define BME280_STATUS_MEASURING (0x08U)
#define BME280_MODE_SLEEP       (0x00U)
#define BME280_MODE_FORCED      (0x01U)

#define BME280_SKIPPED_20BIT (0x80000)
#define BME280_SKIPPED_16BIT (0x8000)

#define BME280_DEFAULT_TIMEOUT_MS (50U)
/** @brief Longer than from reset to the end of `im_update` (Table 1: 2 ms). */
#define BME280_STARTUP_MS (5U)

/* ==== Forward Declarations ================================================ */

static uint16_t s_readU16Le(const uint8_t *pBuf);
static int16_t  s_readS16Le(const uint8_t *pBuf);
static int16_t  s_signExtend12(uint16_t raw12);
static embrHalStatus_t
s_writeReg(const embrDrvBme280Dev_t *pDev, uint8_t reg, uint8_t val);
static embrHalStatus_t s_readRegs(
    const embrDrvBme280Dev_t *pDev,
    uint8_t                   reg,
    uint8_t                  *pOut,
    uint16_t                  len
);
static embrHalStatus_t s_pollStatusClear(
    const embrDrvBme280Dev_t *pDev,
    uint8_t                   mask,
    uint32_t                  withinMs
);
static uint32_t        s_measureMs(const embrDrvBme280Dev_t *pDev);
static uint32_t        s_samples(uint8_t oversampling);
static embrHalStatus_t s_readCalibration(embrDrvBme280Dev_t *pDev);

/* ==== Public Function Implementations ===================================== */

embrHalStatus_t
embrDrvBme280Init
(
    embrDrvBme280Dev_t          *pDev,
    const embrDrvBme280Config_t *pCfg
)
{
    if (pDev == NULL || pCfg == NULL || pCfg->i2c.pOps == NULL ||
        (pCfg->address7 != EMBR_DRV_BME280_ADDR_LOW &&
         pCfg->address7 != EMBR_DRV_BME280_ADDR_HIGH) ||
        pCfg->osrsTemp > EMBR_DRV_BME280_OSRS_16X ||
        pCfg->osrsPress > EMBR_DRV_BME280_OSRS_16X ||
        pCfg->osrsHum > EMBR_DRV_BME280_OSRS_16X)
    {
        return EMBR_HAL_INVALID;
    }

    memset(pDev, 0, sizeof(*pDev));
    pDev->i2c       = pCfg->i2c;
    pDev->address7  = pCfg->address7;
    pDev->osrsTemp  = (uint8_t)pCfg->osrsTemp;
    pDev->osrsPress = (uint8_t)pCfg->osrsPress;
    pDev->osrsHum   = (uint8_t)pCfg->osrsHum;
    pDev->timeoutMs =
        (pCfg->timeoutMs != 0U) ? pCfg->timeoutMs : BME280_DEFAULT_TIMEOUT_MS;

    uint8_t         chipId = 0U;
    embrHalStatus_t status = s_readRegs(pDev, BME280_REG_ID, &chipId, 1U);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    if (chipId != EMBR_DRV_BME280_CHIP_ID)
    {
        return EMBR_HAL_ERROR;
    }

    status = s_writeReg(pDev, BME280_REG_RESET, BME280_RESET_CMD);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    status =
        s_pollStatusClear(pDev, BME280_STATUS_IM_UPDATE, BME280_STARTUP_MS);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    status = s_readCalibration(pDev);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    status = s_writeReg(pDev, BME280_REG_CONFIG, 0x00U);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    // Datasheet §5.4.3: ctrl_hum only takes effect after a write to ctrl_meas.
    status = s_writeReg(pDev, BME280_REG_CTRL_HUM, pDev->osrsHum);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    const uint8_t ctrlMeas =
        (uint8_t)(((uint32_t)pDev->osrsTemp << 5U) |
                  ((uint32_t)pDev->osrsPress << 2U) | BME280_MODE_SLEEP);
    status = s_writeReg(pDev, BME280_REG_CTRL_MEAS, ctrlMeas);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    pDev->bInitialized = true;
    return EMBR_HAL_OK;
}

embrHalStatus_t
embrDrvBme280Measure
(
    const embrDrvBme280Dev_t *pDev,
    embrDrvBme280Reading_t   *pOut
)
{
    if (pDev == NULL || !pDev->bInitialized || pOut == NULL)
    {
        return EMBR_HAL_INVALID;
    }

    // Write ctrl_hum before ctrl_meas so humidity oversampling is latched.
    embrHalStatus_t status =
        s_writeReg(pDev, BME280_REG_CTRL_HUM, pDev->osrsHum);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }
    const uint8_t ctrlMeas =
        (uint8_t)(((uint32_t)pDev->osrsTemp << 5U) |
                  ((uint32_t)pDev->osrsPress << 2U) | BME280_MODE_FORCED);
    status = s_writeReg(pDev, BME280_REG_CTRL_MEAS, ctrlMeas);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    status =
        s_pollStatusClear(pDev, BME280_STATUS_MEASURING, s_measureMs(pDev));
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    uint8_t raw[BME280_DATA_LEN] = {0U};
    status = s_readRegs(pDev, BME280_REG_DATA, raw, BME280_DATA_LEN);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    const int32_t adcPress =
        (int32_t)(((uint32_t)raw[0] << 12U) | ((uint32_t)raw[1] << 4U) |
                  ((uint32_t)raw[2] >> 4U));
    const int32_t adcTemp =
        (int32_t)(((uint32_t)raw[3] << 12U) | ((uint32_t)raw[4] << 4U) |
                  ((uint32_t)raw[5] >> 4U));
    const int32_t adcHum =
        (int32_t)(((uint32_t)raw[6] << 8U) | (uint32_t)raw[7]);

    embrDrvBme280Compensate(&pDev->calib, adcTemp, adcPress, adcHum, pOut);
    if (adcPress == BME280_SKIPPED_20BIT)
    {
        pOut->pressurePa = 0U;
    }
    if (adcHum == BME280_SKIPPED_16BIT)
    {
        pOut->humidityCentiPct = 0U;
    }
    return EMBR_HAL_OK;
}

void
embrDrvBme280Compensate
(
    const embrDrvBme280Calib_t *pCalib,
    int32_t                     adcTemp,
    int32_t                     adcPress,
    int32_t                     adcHum,
    embrDrvBme280Reading_t     *pOut
)
{
    if (pCalib == NULL || pOut == NULL)
    {
        return;
    }

    // NOLINTBEGIN(bugprone-signed-bitwise): the datasheet's formulas shift negative
    // numbers and mean an arithmetic shift, which every compiler here does.

    // Temperature compensation (BME280 Datasheet §4.2.3): output in 0.01 deg C.
    const int64_t tRaw  = (int64_t)adcTemp;
    const int64_t tv1   = (((tRaw >> 3) - ((int64_t)pCalib->digT1 * 2LL)) *
                           (int64_t)pCalib->digT2) >>
                          11;
    const int64_t tDiff = (tRaw >> 4) - (int64_t)pCalib->digT1;
    const int64_t tv2 =
        (((tDiff * tDiff) >> 12) * (int64_t)pCalib->digT3) >> 14;
    const int64_t tFine     = tv1 + tv2;
    pOut->temperatureCentiC = (int32_t)(((tFine * 5LL) + 128LL) >> 8);

    // Pressure compensation (64-bit integer formula, §4.2.3): Q24.8 -> Pa.
    int64_t pv1  = tFine - 128000LL;
    int64_t pv2  = pv1 * pv1 * (int64_t)pCalib->digP6;
    pv2         += (pv1 * (int64_t)pCalib->digP5) * 131072LL; /* * 2^17 */
    pv2         += (int64_t)pCalib->digP4 * 34359738368LL;    /* * 2^35 */
    pv1          = ((pv1 * pv1 * (int64_t)pCalib->digP3) >> 8) +
                   ((pv1 * (int64_t)pCalib->digP2) * 4096LL); /* * 2^12 */
    pv1 = ((140737488355328LL + pv1) * (int64_t)pCalib->digP1) >> 33; /* 2^47 */

    if (pv1 == 0LL)
    {
        pOut->pressurePa = 0U;
    }
    else
    {
        int64_t p = 1048576LL - (int64_t)adcPress;
        p         = (((p * 2147483648LL) - pv2) * 3125LL) / pv1; /* * 2^31 */
        pv1       = ((int64_t)pCalib->digP9 * (p >> 13) * (p >> 13)) >> 25;
        pv2       = ((int64_t)pCalib->digP8 * p) >> 19;
        p         = ((p + pv1 + pv2) >> 8) + ((int64_t)pCalib->digP7 * 16LL);
        pOut->pressurePa = (p > 0LL) ? (uint32_t)(p >> 8) : 0U;
    }

    // Humidity compensation (§4.2.3): Q22.10 %RH converted to 0.01 %RH.
    const int64_t hxBase = tFine - 76800LL;
    const int64_t termA =
        ((((int64_t)adcHum * 16384LL) - ((int64_t)pCalib->digH4 * 1048576LL) -
          ((int64_t)pCalib->digH5 * hxBase)) +
         16384LL) >>
        15;
    const int64_t dryness =
        (((((hxBase * (int64_t)pCalib->digH6) >> 10) *
           (((hxBase * (int64_t)pCalib->digH3) >> 11) + 32768LL)) >>
          10) +
         2097152LL);
    const int64_t termB = ((dryness * (int64_t)pCalib->digH2) + 8192LL) >> 14;
    int64_t       hx    = termA * termB;
    hx -= ((((hx >> 15) * (hx >> 15)) >> 7) * (int64_t)pCalib->digH1) >> 4;
    if (hx < 0LL)
    {
        hx = 0LL;
    }
    else if (hx > 419430400LL)
    {
        hx = 419430400LL;
    }
    const uint64_t humQ22   = (uint64_t)(hx >> 12);
    uint32_t       humCenti = (uint32_t)((humQ22 * 100ULL) >> 10U);
    if (humCenti > 10000U)
    {
        humCenti = 10000U;
    }
    // NOLINTEND(bugprone-signed-bitwise)
    pOut->humidityCentiPct = humCenti;
}

/* ==== Static Function Implementations ===================================== */

static uint16_t
s_readU16Le
(
    const uint8_t *pBuf
)
{
    return (uint16_t)((uint32_t)pBuf[0] | ((uint32_t)pBuf[1] << 8U));
}

static int16_t
s_readS16Le
(
    const uint8_t *pBuf
)
{
    return (int16_t)s_readU16Le(pBuf);
}

static int16_t
s_signExtend12
(
    uint16_t raw12
)
{
    uint16_t val = raw12 & 0x0FFFU;
    if ((val & 0x0800U) != 0U)
    {
        val |= 0xF000U;
    }
    return (int16_t)val;
}

static embrHalStatus_t
s_writeReg
(
    const embrDrvBme280Dev_t *pDev,
    uint8_t                   reg,
    uint8_t                   val
)
{
    const uint8_t tx[2] = {reg, val};
    return embrHalI2cTransfer(
        &pDev->i2c, pDev->address7, tx, 2U, NULL, 0U, pDev->timeoutMs
    );
}

static embrHalStatus_t
s_readRegs
(
    const embrDrvBme280Dev_t *pDev,
    uint8_t                   reg,
    uint8_t                  *pOut,
    uint16_t                  len
)
{
    return embrHalI2cTransfer(
        &pDev->i2c, pDev->address7, &reg, 1U, pOut, len, pDev->timeoutMs
    );
}

/** @brief Waits until the sensor clears @p mask, for at least @p withinMs. */
static embrHalStatus_t
s_pollStatusClear
(
    const embrDrvBme280Dev_t *pDev,
    uint8_t                   mask,
    uint32_t                  withinMs
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    for (;;)
    {
        // Before the read, so that the last one is made after the time is over.
        const bool bLast  = (embrHalSystemGetTickMs() - start) > withinMs;
        uint8_t    regVal = 0U;
        const embrHalStatus_t status =
            s_readRegs(pDev, BME280_REG_STATUS, &regVal, 1U);
        if (status != EMBR_HAL_OK)
        {
            return status;
        }
        if ((regVal & mask) == 0U)
        {
            return EMBR_HAL_OK;
        }
        if (bLast)
        {
            return EMBR_HAL_TIMEOUT;
        }
    }
}

/** @brief The longest a measurement takes, rounded up (Appendix 9.1). */
static uint32_t
s_measureMs
(
    const embrDrvBme280Dev_t *pDev
)
{
    // 1.25 ms, 2.3 ms for each sample, and 0.575 ms for pressure and for humidity.
    const uint32_t samples = s_samples(pDev->osrsTemp) +
                             s_samples(pDev->osrsPress) +
                             s_samples(pDev->osrsHum);
    return ((2400U + (2300U * samples)) / 1000U) + 1U;
}

/** @brief How many samples an oversampling setting takes: 0, 1, 2, 4, 8 or 16. */
static uint32_t
s_samples
(
    uint8_t oversampling
)
{
    return oversampling == 0U ? 0U : 1UL << (oversampling - 1U);
}

static embrHalStatus_t
s_readCalibration
(
    embrDrvBme280Dev_t *pDev
)
{
    uint8_t         c0[BME280_CALIB_00_LEN] = {0U};
    embrHalStatus_t status =
        s_readRegs(pDev, BME280_REG_CALIB_00, c0, BME280_CALIB_00_LEN);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    uint8_t c1[BME280_CALIB_26_LEN] = {0U};
    status = s_readRegs(pDev, BME280_REG_CALIB_26, c1, BME280_CALIB_26_LEN);
    if (status != EMBR_HAL_OK)
    {
        return status;
    }

    embrDrvBme280Calib_t *pCal = &pDev->calib;
    pCal->digT1                = s_readU16Le(&c0[0]);
    pCal->digT2                = s_readS16Le(&c0[2]);
    pCal->digT3                = s_readS16Le(&c0[4]);
    pCal->digP1                = s_readU16Le(&c0[6]);
    pCal->digP2                = s_readS16Le(&c0[8]);
    pCal->digP3                = s_readS16Le(&c0[10]);
    pCal->digP4                = s_readS16Le(&c0[12]);
    pCal->digP5                = s_readS16Le(&c0[14]);
    pCal->digP6                = s_readS16Le(&c0[16]);
    pCal->digP7                = s_readS16Le(&c0[18]);
    pCal->digP8                = s_readS16Le(&c0[20]);
    pCal->digP9                = s_readS16Le(&c0[22]);
    pCal->digH1                = c0[25];

    pCal->digH2 = s_readS16Le(&c1[0]);
    pCal->digH3 = c1[2];
    const uint16_t rawH4 =
        (uint16_t)(((uint32_t)c1[3] << 4U) | ((uint32_t)c1[4] & 0x0FU));
    const uint16_t rawH5 =
        (uint16_t)(((uint32_t)c1[5] << 4U) | ((uint32_t)c1[4] >> 4U));
    pCal->digH4 = s_signExtend12(rawH4);
    pCal->digH5 = s_signExtend12(rawH5);
    pCal->digH6 = (int8_t)c1[6];
    return EMBR_HAL_OK;
}
