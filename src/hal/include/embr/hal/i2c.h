/**
 * @file i2c.h
 * @brief Portable I2C controller HAL interface and opaque factory.
 *
 * Supports 7-bit addressing, combined write-then-read transfers with a repeated
 * start, address probes (both parts empty), blocking polling transfers, and
 * interrupt-driven transfers that report completion through a callback.
 *
 * Speed modes:
 * - Standard mode: up to 100 kHz (#EMBR_HAL_I2C_STD_MAX_HZ) on all boards.
 * - Fast mode: up to 400 kHz (#EMBR_HAL_I2C_FAST_MAX_HZ) on all boards.
 * - Fast-mode Plus: up to 1 MHz (#EMBR_HAL_I2C_FAST_PLUS_MAX_HZ) on STM32G4,
 *   RP2350, ESP32-P4 and ESP32-S3. STM32F4 supports up to 400 kHz only.
 *
 * The actual SCL rate never exceeds `maxHz`.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>
#include <embr/hal/pin.h>
#include <embr/hal/status.h>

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
 * @brief Opaque byte storage size for one concrete platform I2C controller
 *        instance.
 * @since hal 3.0.0
 */
#define EMBR_HAL_I2C_STORAGE_SIZE (256U)

/** @brief Maximum SCL rate in Standard mode (100 kHz). @since hal 3.0.0 */
#define EMBR_HAL_I2C_STD_MAX_HZ (100000U)

/** @brief Maximum SCL rate in Fast mode (400 kHz). @since hal 3.0.0 */
#define EMBR_HAL_I2C_FAST_MAX_HZ (400000U)

/**
 * @brief Maximum SCL rate in Fast-mode Plus (1 MHz).
 *        Supported on STM32G4, RP2350, ESP32-P4 and ESP32-S3; not STM32F4.
 * @since hal 3.0.0
 */
#define EMBR_HAL_I2C_FAST_PLUS_MAX_HZ (1000000U)

/** @brief Highest valid 7-bit I2C target address. @since hal 3.0.0 */
#define EMBR_HAL_I2C_MAX_ADDR7 (0x7FU)

/* ==== Types =============================================================== */

/**
 * @brief Completion callback for embrHalI2cStart().
 *
 * Runs in interrupt context. May call embrHalI2cStart() on the same bus to
 * start the next transfer, and ISR-safe HAL/OS functions. Must not call
 * embrHalI2cTransfer() or embrHalI2cCancel().
 *
 * @param pCtx   Caller context pointer from embrHalI2cConfig_t::pDoneCtx.
 * @param status #EMBR_HAL_OK, #EMBR_HAL_NACK, or #EMBR_HAL_ERROR.
 * @since hal 3.0.0
 */
typedef void (*embrHalI2cDoneFn_t)(void *pCtx, embrHalStatus_t status);

/**
 * @brief Operations table for an I2C controller.
 * @since hal 3.0.0
 */
typedef struct embrHalI2cOps
{
    embrHalStatus_t (*transfer)(
        void          *pCtx,
        uint8_t        address7,
        const uint8_t *pTx,
        uint16_t       txLen,
        uint8_t       *pRx,
        uint16_t       rxLen,
        uint32_t       timeoutMs
    );
    embrHalStatus_t (*start)(
        void          *pCtx,
        uint8_t        address7,
        const uint8_t *pTx,
        uint16_t       txLen,
        uint8_t       *pRx,
        uint16_t       rxLen
    );
    void (*cancel)(void *pCtx);
} embrHalI2cOps_t;

/**
 * @brief Bound I2C controller interface (vtable + backend context pointer).
 * @since hal 3.0.0
 */
typedef struct embrHalI2c
{
    /** Operations vtable. */
    const embrHalI2cOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
    EMBR_HAL_LOCK_MEMBER
} embrHalI2c_t;

/**
 * @brief Caller-owned concrete I2C controller HAL object
 *        (interface + opaque storage).
 * @since hal 3.0.0
 */
typedef struct embrHalI2cObj
{
    /** Bound polymorphic interface. */
    embrHalI2c_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_I2C_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalI2cObj_t;

/**
 * @brief Platform-neutral configuration for an I2C controller.
 * @since hal 3.0.0
 */
typedef struct embrHalI2cConfig
{
    /**
     * Controller instance number: 1..3 on STM32F4, 1..4 on STM32G4,
     * 0..1 on RP2350, ESP32-P4 and ESP32-S3.
     */
    uint8_t unit;
    /**
     * Fastest SCL clock in Hz (up to 400 kHz on STM32F4; up to 1 MHz on
     * STM32G4, RP2350, ESP32-P4 and ESP32-S3). The bus never exceeds this.
     */
    uint32_t     maxHz;
    embrHalPin_t pinScl;
    embrHalPin_t pinSda;
    /** Enable internal pull-up resistors on SCL and SDA. */
    bool bPullUps;
    /** Interrupt priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
    /** Optional completion callback for embrHalI2cStart(); runs in ISR. */
    embrHalI2cDoneFn_t doneCb;
    /** Caller context passed to @ref doneCb. */
    void *pDoneCtx;
    /** Optional backend-specific configuration (NULL when unused). */
    const void *pBackend;
} embrHalI2cConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`.
 *
 * If SDA is held low by a stuck target device, clocks SCL up to nine times and
 * emits a STOP condition before enabling the I2C controller. From a task only.
 *
 * @return True on success; false on invalid unit, pins, or clock rate.
 * @since hal 3.0.0
 */
bool embrHalI2cCreate(embrHalI2cObj_t *pObj, const embrHalI2cConfig_t *pCfg);

/**
 * @brief Dispatches the I2C peripheral interrupt (event and error vectors on
 *        STM32) for @p pObj. From an interrupt only.
 * @since hal 3.0.0
 */
void embrHalI2cIrqHandler(embrHalI2cObj_t *pObj);

/**
 * @brief Performs a blocking I2C transfer: writes @p txLen bytes from @p pTx,
 *        then reads @p rxLen bytes into @p pRx after a repeated start.
 *
 * Either part may be empty; when both are empty, probes @p address7. From a
 * task only.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, #EMBR_HAL_BUSY, #EMBR_HAL_NACK,
 *         #EMBR_HAL_ERROR (bus error or arbitration lost), or
 *         #EMBR_HAL_TIMEOUT.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalI2cTransfer(
    const embrHalI2c_t *pI2c,
    uint8_t             address7,
    const uint8_t      *pTx,
    uint16_t            txLen,
    uint8_t            *pRx,
    uint16_t            rxLen,
    uint32_t            timeoutMs
)
{
    if (pI2c == NULL || pI2c->pOps == NULL || pI2c->pOps->transfer == NULL ||
        address7 > EMBR_HAL_I2C_MAX_ADDR7 || (txLen > 0U && pTx == NULL) ||
        (rxLen > 0U && pRx == NULL))
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pI2c, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status = pI2c->pOps->transfer(
        pI2c->pCtx, address7, pTx, txLen, pRx, rxLen, timeoutMs
    );
    EMBR_HAL_LOCK_GIVE(pI2c);
    return status;
}

/**
 * @brief Starts an interrupt-driven I2C transfer: writes @p txLen bytes from
 *        @p pTx, then reads @p rxLen bytes into @p pRx after a repeated start.
 *
 * Either part may be empty; when both are empty, probes @p address7. Buffers
 * must remain valid until `doneCb` runs or embrHalI2cCancel() returns. May be
 * called from a task or from `doneCb` (interrupt context); therefore does not
 * take the task mutex and uses internal synchronization instead.
 *
 * @return #EMBR_HAL_OK, #EMBR_HAL_INVALID, or #EMBR_HAL_BUSY if a transfer is
 *         already running.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalI2cStart(
    const embrHalI2c_t *pI2c,
    uint8_t             address7,
    const uint8_t      *pTx,
    uint16_t            txLen,
    uint8_t            *pRx,
    uint16_t            rxLen
)
{
    if (pI2c == NULL || pI2c->pOps == NULL || pI2c->pOps->start == NULL ||
        address7 > EMBR_HAL_I2C_MAX_ADDR7 || (txLen > 0U && pTx == NULL) ||
        (rxLen > 0U && pRx == NULL))
    {
        return EMBR_HAL_INVALID;
    }
    return pI2c->pOps->start(pI2c->pCtx, address7, pTx, txLen, pRx, rxLen);
}

/**
 * @brief Cancels any in-flight interrupt-driven transfer and leaves the bus
 *        free and usable afterwards.
 *
 * After this call returns, `doneCb` will not run again for the cancelled
 * transfer (including when the interrupt ran on another core). From a task
 * only.
 *
 * @since hal 3.0.0
 */
static inline void
embrHalI2cCancel(
    const embrHalI2c_t *pI2c
)
{
    if (pI2c == NULL || pI2c->pOps == NULL || pI2c->pOps->cancel == NULL)
    {
        return;
    }
    if (!EMBR_HAL_LOCK_TAKE(pI2c, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pI2c->pOps->cancel(pI2c->pCtx);
    EMBR_HAL_LOCK_GIVE(pI2c);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
