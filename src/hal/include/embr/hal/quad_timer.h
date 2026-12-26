/**
 * @file quad_timer.h
 * @brief Portable 16-bit hardware quadrature encoder timer HAL interface and
 *        factory.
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
 * @brief Opaque byte storage size for one concrete platform quadrature timer
 *        instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_QUAD_TIMER_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/**
 * @brief Operations table for a 16-bit quadrature encoder timer peripheral.
 * @since hal 1.0.0
 */
typedef struct embrHalQuadTimerOps
{
    /** Starts quadrature counting. */
    bool (*start)(void *pCtx);
    /** Reads current 16-bit hardware counter. */
    uint16_t (*getCount)(void *pCtx);
    /** Writes 16-bit hardware counter. */
    void (*setCount)(void *pCtx, uint16_t count);
} embrHalQuadTimerOps_t;

/**
 * @brief Bound quadrature timer interface (vtable + backend context).
 * @since hal 1.0.0
 */
typedef struct embrHalQuadTimer
{
    /** Operations vtable. */
    const embrHalQuadTimerOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} embrHalQuadTimer_t;

/**
 * @brief Caller-owned concrete quadrature timer HAL object
 *        (interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalQuadTimerObj
{
    /** Bound polymorphic interface. */
    embrHalQuadTimer_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_QUAD_TIMER_STORAGE_SIZE];
} embrHalQuadTimerObj_t;

/**
 * @brief Platform-neutral configuration for a hardware quadrature encoder
 *        timer.
 * @since hal 1.0.0
 */
typedef struct embrHalQuadTimerConfig
{
    /** The chip's counter: on STM32 the timer (`3` is TIM3). */
    uint8_t unit;
    /**
     * Pulses shorter than this are noise and don't count; 0 counts every edge.
     * The hardware's nearest longer filter, or its longest. The RP2350 has none.
     */
    uint32_t     glitchNs;
    embrHalPin_t pinA;
    embrHalPin_t pinB;
} embrHalQuadTimerConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalQuadTimerCreate(
    embrHalQuadTimerObj_t          *pObj,
    const embrHalQuadTimerConfig_t *pCfg
);

/** @brief Starts quadrature counting on a bound timer. @since hal 1.0.0 */
static inline bool
embrHalQuadTimerStart(
    const embrHalQuadTimer_t *pTimer
)
{
    if (pTimer != NULL && pTimer->pOps != NULL && pTimer->pOps->start != NULL)
    {
        return pTimer->pOps->start(pTimer->pCtx);
    }
    return false;
}

/**
 * @brief Reads the current 16-bit counter from a bound quadrature timer.
 * @since hal 1.0.0
 */
static inline uint16_t
embrHalQuadTimerGetCount(
    const embrHalQuadTimer_t *pTimer
)
{
    if (pTimer != NULL && pTimer->pOps != NULL &&
        pTimer->pOps->getCount != NULL)
    {
        return pTimer->pOps->getCount(pTimer->pCtx);
    }
    return 0U;
}

/**
 * @brief Sets the 16-bit counter on a bound quadrature timer.
 * @since hal 1.0.0
 */
static inline void
embrHalQuadTimerSetCount(
    const embrHalQuadTimer_t *pTimer,
    uint16_t                  count
)
{
    if (pTimer != NULL && pTimer->pOps != NULL &&
        pTimer->pOps->setCount != NULL)
    {
        pTimer->pOps->setCount(pTimer->pCtx, count);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
