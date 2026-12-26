/**
 * @file bme280.h
 * @brief Portable Bosch BME280 environmental sensor driver over I2C (C11,
 *        no floating point, no global state).
 *
 * Performs forced-mode measurements with caller-chosen oversampling, reads
 * factory trimming coefficients at initialization, and computes temperature in
 * 0.01 deg C, pressure in Pa, and relative humidity in 0.01 %RH using Bosch's
 * integer compensation formulas (BME280 Datasheet §4.2.3).
 *
 * @defgroup embr_drv_bme280 Driver: BME280 Sensor (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/i2c.h>
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief 7-bit I2C address when SDO is tied low. @since drv_bme280 1.0.0 */
#define EMBR_DRV_BME280_ADDR_LOW (0x76U)

/** @brief 7-bit I2C address when SDO is tied high. @since drv_bme280 1.0.0 */
#define EMBR_DRV_BME280_ADDR_HIGH (0x77U)

/** @brief Expected value of the BME280 ID register (`0xD0`). @since drv_bme280 1.0.0 */
#define EMBR_DRV_BME280_CHIP_ID (0x60U)

/* ==== Types =============================================================== */

/**
 * @brief Oversampling setting for temperature, pressure, or humidity.
 * @since drv_bme280 1.0.0
 */
typedef enum embrDrvBme280Oversampling
{
    EMBR_DRV_BME280_OSRS_SKIP = 0U, /**< Output skipped. */
    EMBR_DRV_BME280_OSRS_1X   = 1U,
    EMBR_DRV_BME280_OSRS_2X   = 2U,
    EMBR_DRV_BME280_OSRS_4X   = 3U,
    EMBR_DRV_BME280_OSRS_8X   = 4U,
    EMBR_DRV_BME280_OSRS_16X  = 5U,
} embrDrvBme280Oversampling_t;

/**
 * @brief Factory trimming parameters read from NVM (BME280 Datasheet Table 16).
 * @since drv_bme280 1.0.0
 */
typedef struct embrDrvBme280Calib
{
    uint16_t digT1;
    int16_t  digT2;
    int16_t  digT3;
    uint16_t digP1;
    int16_t  digP2;
    int16_t  digP3;
    int16_t  digP4;
    int16_t  digP5;
    int16_t  digP6;
    int16_t  digP7;
    int16_t  digP8;
    int16_t  digP9;
    uint8_t  digH1;
    int16_t  digH2;
    uint8_t  digH3;
    int16_t  digH4;
    int16_t  digH5;
    int8_t   digH6;
} embrDrvBme280Calib_t;

/**
 * @brief Compensated BME280 sensor reading in integer units.
 * @since drv_bme280 1.0.0
 */
typedef struct embrDrvBme280Reading
{
    /** Temperature in 0.01 deg C (e.g. 2508 = 25.08 deg C). */
    int32_t temperatureCentiC;
    /** Atmospheric pressure in Pa (e.g. 100653 = 1006.53 hPa). */
    uint32_t pressurePa;
    /** Relative humidity in 0.01 %RH (0..10000, e.g. 4633 = 46.33 %RH). */
    uint32_t humidityCentiPct;
} embrDrvBme280Reading_t;

/**
 * @brief Configuration passed to embrDrvBme280Init().
 * @since drv_bme280 1.0.0
 */
typedef struct embrDrvBme280Config
{
    /** Bound I2C bus interface. */
    embrHalI2c_t i2c;
    /** 7-bit I2C address (#EMBR_DRV_BME280_ADDR_LOW or #EMBR_DRV_BME280_ADDR_HIGH). */
    uint8_t                     address7;
    embrDrvBme280Oversampling_t osrsTemp;
    embrDrvBme280Oversampling_t osrsPress;
    embrDrvBme280Oversampling_t osrsHum;
    /** Timeout in ms for each I2C transfer (0 uses default 50 ms). */
    uint32_t timeoutMs;
} embrDrvBme280Config_t;

/**
 * @brief Per-instance BME280 driver state (caller-owned, no global state).
 * @since drv_bme280 1.0.0
 */
typedef struct embrDrvBme280Dev
{
    embrHalI2c_t         i2c;
    uint8_t              address7;
    uint8_t              osrsTemp;
    uint8_t              osrsPress;
    uint8_t              osrsHum;
    uint32_t             timeoutMs;
    embrDrvBme280Calib_t calib;
    bool                 bInitialized;
} embrDrvBme280Dev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Verifies the chip ID (`0x60`), resets the sensor, loads factory
 *        calibration coefficients, and applies the chosen oversampling.
 *        From a task only.
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_NACK, #EMBR_HAL_ERROR,
 *         or #EMBR_HAL_TIMEOUT.
 * @since drv_bme280 1.0.0
 */
embrHalStatus_t
embrDrvBme280Init(embrDrvBme280Dev_t *pDev, const embrDrvBme280Config_t *pCfg);

/**
 * @brief Triggers one forced-mode measurement, polls `status.measuring` until
 *        complete, burst-reads raw ADC registers (`0xF7..0xFE`), and computes
 *        compensated readings into @p pOut. From a task only.
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_NACK, #EMBR_HAL_ERROR,
 *         or #EMBR_HAL_TIMEOUT.
 * @since drv_bme280 1.0.0
 */
embrHalStatus_t embrDrvBme280Measure(
    const embrDrvBme280Dev_t *pDev,
    embrDrvBme280Reading_t   *pOut
);

/**
 * @brief Applies Bosch's integer compensation formulas (BME280 Datasheet §4.2.3)
 *        to raw ADC counts @p adcTemp (20-bit), @p adcPress (20-bit), and
 *        @p adcHum (16-bit) using @p pCalib. No floating point.
 * @since drv_bme280 1.0.0
 */
void embrDrvBme280Compensate(
    const embrDrvBme280Calib_t *pCalib,
    int32_t                     adcTemp,
    int32_t                     adcPress,
    int32_t                     adcHum,
    embrDrvBme280Reading_t     *pOut
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_bme280 */
