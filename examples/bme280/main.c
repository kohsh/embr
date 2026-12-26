/**
 * @file main.c
 * @brief Initializes the Bosch BME280 driver over I2C, performs a forced-mode
 *        measurement, and checks the readings against the twin's set values.
 */

/* ==== Application Includes ================================================ */
#include "pins.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/bme280/bme280.h>
#include <embr/example/example.h>
#include <embr/hal/i2c.h>

/* ==== Constants =========================================================== */

#define I2C_RATE_HZ            (100000U)
#define I2C_IRQ_PRIO           (5U)
#define EXPECTED_TEMP_CENTI_C  (2345)
#define EXPECTED_PRESS_PA      (101325U)
#define EXPECTED_HUM_CENTI_PCT (5520U)

/* ==== Static Variables ==================================================== */

static embrHalI2cObj_t    s_i2c;
static embrDrvBme280Dev_t s_bme;

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("bme280");

    const embrHalI2cConfig_t i2cCfg = {
        .unit     = EXAMPLE_I2C_UNIT,
        .maxHz    = I2C_RATE_HZ,
        .pinScl   = EXAMPLE_I2C_PIN_SCL,
        .pinSda   = EXAMPLE_I2C_PIN_SDA,
        .bPullUps = true,
        .irqPrio  = I2C_IRQ_PRIO,
    };
    embrExampleRequire(embrHalI2cCreate(&s_i2c, &i2cCfg), "i2c create");

    const embrDrvBme280Config_t bmeCfg = {
        .i2c      = s_i2c.iface,
        .address7 = EMBR_DRV_BME280_ADDR_LOW,
        // The slowest: a measurement takes up to 113 ms.
        .osrsTemp  = EMBR_DRV_BME280_OSRS_16X,
        .osrsPress = EMBR_DRV_BME280_OSRS_16X,
        .osrsHum   = EMBR_DRV_BME280_OSRS_16X,
        .timeoutMs = 50U,
    };
    embrExampleRequire(
        embrDrvBme280Init(&s_bme, &bmeCfg) == EMBR_HAL_OK, "bme280 init"
    );

    embrDrvBme280Reading_t reading = {0};
    embrExampleRequire(
        embrDrvBme280Measure(&s_bme, &reading) == EMBR_HAL_OK, "bme280 measure"
    );

    embrExamplePrintValue("temp_centi_c", (uint32_t)reading.temperatureCentiC);
    embrExamplePrintValue("press_pa", reading.pressurePa);
    embrExamplePrintValue("hum_centi_pct", reading.humidityCentiPct);

    embrExampleRequire(
        reading.temperatureCentiC >= (EXPECTED_TEMP_CENTI_C - 2) &&
            reading.temperatureCentiC <= (EXPECTED_TEMP_CENTI_C + 2),
        "temperature mismatch"
    );
    embrExampleRequire(
        reading.pressurePa >= (EXPECTED_PRESS_PA - 10U) &&
            reading.pressurePa <= (EXPECTED_PRESS_PA + 10U),
        "pressure mismatch"
    );
    embrExampleRequire(
        reading.humidityCentiPct >= (EXPECTED_HUM_CENTI_PCT - 5U) &&
            reading.humidityCentiPct <= (EXPECTED_HUM_CENTI_PCT + 5U),
        "humidity mismatch"
    );

    embrExamplePass();
}
