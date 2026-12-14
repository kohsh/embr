/**
 * @file led.h
 * @brief Portable digital status LED driver owning its GPIO HAL resource.
 *
 * @defgroup embr_drv_led Driver: LED (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Configuration passed to `embrDrvLedInit()`. @since drv_led 1.0.0 */
typedef struct embrDrvLedConfig
{
    /** @brief Hardware GPIO config (used when `gpio.pOps == NULL`). */
    const embrHalGpioConfig_t *pGpioCfg;
    /** @brief Optional pre-bound GPIO interface (for host mocks). */
    embrHalGpio_t gpio;
    /** @brief True if logic LOW illuminates the LED. */
    bool bActiveLow;
    /** @brief Initial logical LED state. */
    bool bInitialOn;
} embrDrvLedConfig_t;

/**
 * @brief Per-instance status LED device owning its GPIO HAL object.
 * @since drv_led 1.0.0
 */
typedef struct embrDrvLedDev
{
    /** @brief Owned GPIO HAL object. */
    embrHalGpioObj_t gpio;
    /** @brief Polarity inversion flag. */
    bool bActiveLow;
    /** @brief Current logical LED state. */
    bool bOn;
    /** @brief True once `embrDrvLedInit()` succeeds. */
    bool bInitialized;
} embrDrvLedDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes an LED device and its owned GPIO HAL resource.
 * @since drv_led 1.0.0
 */
bool embrDrvLedInit(embrDrvLedDev_t *pDev, const embrDrvLedConfig_t *pCfg);

/**
 * @brief Drives the LED logically on or off (respecting `bActiveLow`).
 * @since drv_led 1.0.0
 */
void embrDrvLedSet(embrDrvLedDev_t *pDev, bool bOn);

/** @brief Returns the last applied logical LED state. @since drv_led 1.0.0 */
bool embrDrvLedGet(const embrDrvLedDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_led */
