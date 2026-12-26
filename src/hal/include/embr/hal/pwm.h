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
#include <embr/hal/pin.h>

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

/** @brief The duty of an output that is always high; 0 is always low. @since hal 3.0.0 */
#define EMBR_HAL_PWM_DUTY_FULL (0xFFFFU)

/* ==== Types =============================================================== */

/**
 * @brief Operations table for a single hardware PWM output channel.
 * @since hal 1.0.0
 */
typedef struct embrHalPwmOps
{
    /** Starts PWM waveform generation. */
    bool (*start)(void *pCtx);
    /** Sets the share of each period the output is high. @since hal 3.0.0 */
    void (*setDuty)(void *pCtx, uint16_t duty);
    /** Returns the frequency the hardware really makes, in Hz. @since hal 3.0.0 */
    uint32_t (*getFrequencyHz)(void *pCtx);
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
    /**
     * The chip's PWM unit and channel that reach the pin: on STM32 the timer
     * (`2` is TIM2) and its channel; on the ESP32s any of the LEDC's. The
     * RP2350 takes both from the pin.
     */
    uint8_t             unit;
    embrHalPwmChannel_t channel;
    embrHalPin_t        pin;
    /**
     * Periods per second. Outputs on the same unit share it. The hardware may
     * only come close: embrHalPwmGetFrequencyHz() says what it is.
     */
    uint32_t frequencyHz;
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
 * @brief Makes the output high for @p duty of each period, from 0 (never) to
 *        #EMBR_HAL_PWM_DUTY_FULL (always).
 * @since hal 3.0.0
 */
static inline void
embrHalPwmSetDuty(
    const embrHalPwm_t *pPwm,
    uint16_t            duty
)
{
    if (pPwm != NULL && pPwm->pOps != NULL && pPwm->pOps->setDuty != NULL)
    {
        pPwm->pOps->setDuty(pPwm->pCtx, duty);
    }
}

/** @brief The frequency the output really has, in Hz; 0 if unknown. @since hal 3.0.0 */
static inline uint32_t
embrHalPwmGetFrequencyHz(
    const embrHalPwm_t *pPwm
)
{
    if (pPwm != NULL && pPwm->pOps != NULL &&
        pPwm->pOps->getFrequencyHz != NULL)
    {
        return pPwm->pOps->getFrequencyHz(pPwm->pCtx);
    }
    return 0U;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
