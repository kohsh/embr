/**
 * @file gpio.h
 * @brief Portable digital GPIO HAL interface and opaque factory declaration.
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
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform GPIO pin instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_GPIO_STORAGE_SIZE (16U)

/* ==== Types =============================================================== */

/** @brief Portable GPIO port identifiers. @since hal 1.0.0 */
typedef enum embrHalGpioPort
{
    EMBR_HAL_GPIO_PORT_A = 0U,
    EMBR_HAL_GPIO_PORT_B,
    EMBR_HAL_GPIO_PORT_C,
    EMBR_HAL_GPIO_PORT_D,
    EMBR_HAL_GPIO_PORT_E,
    EMBR_HAL_GPIO_PORT_H,
    /** Flat GPIO numbering (`0..255`) for non-banked controllers. @since hal 2.0.0 */
    EMBR_HAL_GPIO_PORT_FLAT,
} embrHalGpioPort_t;

/** @brief Portable GPIO direction / output driver modes. @since hal 1.0.0 */
typedef enum embrHalGpioMode
{
    EMBR_HAL_GPIO_MODE_INPUT = 0U,
    EMBR_HAL_GPIO_MODE_OUTPUT_PP,
    EMBR_HAL_GPIO_MODE_OUTPUT_OD,
} embrHalGpioMode_t;

/** @brief Portable GPIO internal pull resistor modes. @since hal 1.0.0 */
typedef enum embrHalGpioPull
{
    EMBR_HAL_GPIO_PULL_NONE = 0U,
    EMBR_HAL_GPIO_PULL_UP,
    EMBR_HAL_GPIO_PULL_DOWN,
} embrHalGpioPull_t;

/**
 * @brief Portable GPIO slew-rate / output drive speed levels.
 * @since hal 1.0.0
 */
typedef enum embrHalGpioSpeed
{
    EMBR_HAL_GPIO_SPEED_LOW = 0U,
    EMBR_HAL_GPIO_SPEED_MEDIUM,
    EMBR_HAL_GPIO_SPEED_HIGH,
    EMBR_HAL_GPIO_SPEED_VERY_HIGH,
} embrHalGpioSpeed_t;

/**
 * @brief Portable alternate-function pin descriptor (`pin` is `0..15` on STM32
 *        ports `A..H`, or direct GPIO number `0..255` when `port ==
 *        #EMBR_HAL_GPIO_PORT_FLAT`; `alternate` is AF/mux index).
 * @since hal 1.0.0
 */
typedef struct embrHalGpioAfPin
{
    embrHalGpioPort_t  port;
    uint8_t            pin;
    embrHalGpioPull_t  pull;
    embrHalGpioSpeed_t speed;
    uint8_t            alternate;
} embrHalGpioAfPin_t;

/** @brief Operations table for a single digital GPIO pin. @since hal 1.0.0 */
typedef struct embrHalGpioOps
{
    /** Returns true for logic HIGH, false for LOW. */
    bool (*read)(void *pCtx);
    /** Drives pin HIGH (true) or LOW (false). */
    void (*write)(void *pCtx, bool bHigh);
} embrHalGpioOps_t;

/**
 * @brief Bound digital GPIO pin interface (vtable + backend context).
 * @since hal 1.0.0
 */
typedef struct embrHalGpio
{
    /** Operations vtable. */
    const embrHalGpioOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} embrHalGpio_t;

/**
 * @brief Caller-owned concrete GPIO HAL object
 *        (portable interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalGpioObj
{
    /** Bound polymorphic interface. */
    embrHalGpio_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_GPIO_STORAGE_SIZE];
} embrHalGpioObj_t;

/**
 * @brief Platform-neutral configuration for a digital GPIO pin.
 * @since hal 1.0.0
 */
typedef struct embrHalGpioConfig
{
    embrHalGpioPort_t port;
    /** Pin number (`0..15` on ports `A..H`, `0..255` on #EMBR_HAL_GPIO_PORT_FLAT). */
    uint8_t            pin;
    embrHalGpioMode_t  mode;
    embrHalGpioPull_t  pull;
    embrHalGpioSpeed_t speed;
    /** Applied before enabling output mode. */
    bool bInitialHigh;
} embrHalGpioConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalGpioCreate(embrHalGpioObj_t *pObj, const embrHalGpioConfig_t *pCfg);

/**
 * @brief Configures a pin in push-pull alternate-function mode via
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalGpioConfigureAf(const embrHalGpioAfPin_t *pAf);

/**
 * @brief Reads the current logic level of a bound GPIO pin (false if unbound).
 * @since hal 1.0.0
 */
static inline bool
embrHalGpioRead(
    const embrHalGpio_t *pGpio
)
{
    if (pGpio != NULL && pGpio->pOps != NULL && pGpio->pOps->read != NULL)
    {
        return pGpio->pOps->read(pGpio->pCtx);
    }
    return false;
}

/**
 * @brief Writes a logic level to a bound GPIO pin (no-op if unbound).
 * @since hal 1.0.0
 */
static inline void
embrHalGpioWrite(
    const embrHalGpio_t *pGpio,
    bool                 bHigh
)
{
    if (pGpio != NULL && pGpio->pOps != NULL && pGpio->pOps->write != NULL)
    {
        pGpio->pOps->write(pGpio->pCtx, bHigh);
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
