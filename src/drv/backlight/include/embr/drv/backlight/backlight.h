/**
 * @file backlight.h
 * @brief Portable PWM backlight driver decoupled from hardware timers via
 *        @ref embr_hal.
 *
 * @defgroup embr_drv_backlight Driver: Backlight (C11)
 * @brief A host-testable driver with no global state: it works on an
 *        instance object passed by pointer, through @ref embr_hal and
 *        @ref embr_os.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/pwm.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Static configuration passed to `embrDrvBacklightInit()`.
 * @since drv_backlight 1.0.0
 */
typedef struct embrDrvBacklightConfig
{
    /** @brief Hardware PWM config (used when `pwm.pOps == NULL`). */
    const embrHalPwmConfig_t *pPwmCfg;
    /** @brief Optional pre-bound PWM interface (for host mocks). */
    embrHalPwm_t pwm;
    /** @brief Timer compare value corresponding to 100% brightness. */
    uint32_t maxCompare;
    /** @brief Initial brightness percentage [0..100]. */
    uint8_t initialPct;
    /** @brief True if 0 compare = full brightness (inverted PWM). */
    bool bActiveLow;
} embrDrvBacklightConfig_t;

/**
 * @brief Per-instance backlight device owning its PWM HAL object.
 * @since drv_backlight 1.0.0
 */
typedef struct embrDrvBacklightDev
{
    /** @brief Owned PWM HAL object. */
    embrHalPwmObj_t pwm;
    /** @brief Compare value at 100% duty. */
    uint32_t maxCompare;
    /** @brief Last applied brightness percentage [0..100]. */
    uint8_t currentPct;
    /** @brief Polarity inversion flag. */
    bool bActiveLow;
    /** @brief True once `embrDrvBacklightInit()` succeeds. */
    bool bInitialized;
} embrDrvBacklightDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes a backlight device instance, sets initial duty, and starts
 *        PWM.
 * @param pDev Backlight device instance pointer.
 * @param pCfg Configuration binding PWM HAL handle, scale, polarity, and
 *             initial brightness.
 * @return true on success.
 * @since drv_backlight 1.0.0
 */
bool embrDrvBacklightInit(
    embrDrvBacklightDev_t          *pDev,
    const embrDrvBacklightConfig_t *pCfg
);

/**
 * @brief Sets LCD backlight brightness percentage [0..100] (values > 100 clamp
 *        to 100).
 * @param pDev    Backlight device instance pointer.
 * @param percent Desired brightness percentage.
 * @since drv_backlight 1.0.0
 */
void embrDrvBacklightSet(embrDrvBacklightDev_t *pDev, uint8_t percent);

/**
 * @brief Returns the last applied brightness percentage [0..100].
 * @param pDev Backlight device instance pointer.
 * @return Current brightness percentage, or 0 if @p pDev is NULL.
 * @since drv_backlight 1.0.0
 */
uint8_t embrDrvBacklightGet(const embrDrvBacklightDev_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_backlight */
