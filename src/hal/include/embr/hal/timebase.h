/**
 * @file timebase.h
 * @brief Opaque-handle dedicated hardware timer tick timebase interface.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one platform timebase HAL instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_TIMEBASE_STORAGE_SIZE (256U)

/* ==== Types =============================================================== */

/** @brief Caller-owned concrete timebase HAL object. @since hal 1.0.0 */
typedef struct embrHalTimebaseObj
{
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_TIMEBASE_STORAGE_SIZE];
} embrHalTimebaseObj_t;

/**
 * @brief Platform-neutral configuration for the dedicated HAL tick timer.
 * @since hal 1.0.0
 */
typedef struct embrHalTimebaseConfig
{
    /** Hardware timer instance number (e.g. `11` for TIM11). */
    uint8_t timerId;
    /** Tick interrupt frequency in Hz (typically 1000). */
    uint32_t tickHz;
} embrHalTimebaseConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Binds the caller-owned timebase object and configuration before
 *        `embrHalSystemInit()` / `HAL_InitTick()`.
 * @param pObj Caller-owned opaque timebase storage (must remain valid for the
 *             lifetime of the firmware).
 * @param pCfg Timer selection and tick rate configuration (copied internally).
 * @since hal 1.0.0
 */
void embrHalTimebaseBind(
    embrHalTimebaseObj_t          *pObj,
    const embrHalTimebaseConfig_t *pCfg
);

/**
 * @brief Handles the hardware timer update interrupt for @p pObj.
 * @since hal 1.0.0
 */
void embrHalTimebaseIrqHandler(embrHalTimebaseObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
