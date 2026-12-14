/**
 * @file pwm.h
 * @brief Portable PWM output channel HAL interface and opaque factory
 *        declaration.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform PWM channel
 *        instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_PWM_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/**
 * @brief Operations table for a single hardware PWM output channel.
 * @since hal 1.0.0
 */
typedef struct embrHalPwmOps
{
    /** Starts PWM waveform generation. */
    bool (*start)(void *pCtx);
    /** Updates raw compare/duty register value. */
    void (*setCompare)(void *pCtx, uint32_t cmp);
} embrHalPwmOps_t;

/**
 * @brief Bound PWM channel interface (vtable + backend context pointer).
 * @since hal 1.0.0
 */
typedef struct embrHalPwm
{
    /** Operations vtable. */
    const embrHalPwmOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} embrHalPwm_t;

/**
 * @brief Caller-owned concrete PWM HAL object
 *        (portable interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalPwmObj
{
    /** Bound polymorphic interface. */
    embrHalPwm_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_PWM_STORAGE_SIZE];
} embrHalPwmObj_t;

/** @brief Portable PWM output channel identifiers. @since hal 1.0.0 */
typedef enum embrHalPwmChannel
{
    EMBR_HAL_PWM_CH_1 = 0U,
    EMBR_HAL_PWM_CH_2,
    EMBR_HAL_PWM_CH_3,
    EMBR_HAL_PWM_CH_4,
} embrHalPwmChannel_t;

/**
 * @brief Platform-neutral configuration for a timer PWM output channel.
 * @since hal 1.0.0
 */
typedef struct embrHalPwmConfig
{
    /** Hardware timer instance number (e.g. `2` for TIM2). */
    uint8_t             timerId;
    embrHalPwmChannel_t channel;
    uint32_t            prescaler;
    uint32_t            period;
    embrHalGpioAfPin_t  pin;
} embrHalPwmConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalPwmCreate(embrHalPwmObj_t *pObj, const embrHalPwmConfig_t *pCfg);

/** @brief Starts PWM generation on a bound channel. @since hal 1.0.0 */
static inline bool
embrHalPwmStart(
    const embrHalPwm_t *pPwm
)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->start != NULL)
    {
        return pPwm->pOps->start(pPwm->pCtx);
    }
    return false;
}

/**
 * @brief Sets the raw compare value on a bound PWM channel.
 * @since hal 1.0.0
 */
static inline void
embrHalPwmSetCompare(
    const embrHalPwm_t *pPwm,
    uint32_t            compare
)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->setCompare != NULL)
    {
        pPwm->pOps->setCompare(pPwm->pCtx, compare);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
