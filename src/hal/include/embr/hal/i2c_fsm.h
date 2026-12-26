/**
 * @file i2c_fsm.h
 * @brief Portable task/ISR state machine shared by all I2C HAL backends.
 *
 * Keeps no vendor types so host unit, exhaustive-interleaving, and TSan tests
 * exercise the exact synchronization and state transitions that run on all
 * six boards.
 *
 * Synchronization contract:
 * - Every shared field is read or written only while holding the spinlock
 *   (`embrHalI2cFsmLock()` / `embrHalI2cFsmUnlock()`). On MCUs, callers mask
 *   local interrupts before acquiring the spinlock so a same-core ISR cannot
 *   preempt a lock holder and deadlock.
 * - On completion, the ISR moves `mode` to #EMBR_HAL_I2C_MODE_IDLE and
 *   increments `inCallback` before dropping the lock and invoking `doneCb`,
 *   allowing `doneCb` to call embrHalI2cStart() immediately.
 * - Cancel sets `mode` to #EMBR_HAL_I2C_MODE_CANCELLING while holding the lock,
 *   stops the peripheral, then waits outside the lock until `inCallback == 0`
 *   before returning `mode` to #EMBR_HAL_I2C_MODE_IDLE. While `CANCELLING`,
 *   any concurrent start from an in-flight callback on another core sees
 *   #EMBR_HAL_BUSY, guaranteeing `doneCb` cannot run again once cancel returns.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/i2c.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Top-level lifecycle state of an I2C controller. @since hal 3.0.0 */
typedef enum embrHalI2cMode
{
    EMBR_HAL_I2C_MODE_IDLE = 0U,
    EMBR_HAL_I2C_MODE_ACTIVE,
    EMBR_HAL_I2C_MODE_CANCELLING,
    EMBR_HAL_I2C_MODE_BLOCKING,
} embrHalI2cMode_t;

/** @brief Wire phase of an active I2C transfer. @since hal 3.0.0 */
typedef enum embrHalI2cPhase
{
    EMBR_HAL_I2C_PHASE_IDLE = 0U,
    EMBR_HAL_I2C_PHASE_PROBE,
    EMBR_HAL_I2C_PHASE_TX,
    EMBR_HAL_I2C_PHASE_RX,
    EMBR_HAL_I2C_PHASE_STOP,
} embrHalI2cPhase_t;

/**
 * @brief Shared task/ISR state of one I2C controller.
 * @since hal 3.0.0
 */
typedef struct embrHalI2cFsm
{
    volatile uint32_t  spin;
    embrHalI2cMode_t   mode;
    uint32_t           inCallback;
    uint32_t           generation;
    embrHalI2cDoneFn_t doneCb;
    void              *pDoneCtx;
    uint8_t            address7;
    const uint8_t     *pTx;
    uint16_t           txLen;
    uint16_t           txPos;
    uint8_t           *pRx;
    uint16_t           rxLen;
    uint16_t           rxPos;
    embrHalI2cPhase_t  phase;
} embrHalI2cFsm_t;

/**
 * @brief Captured completion callback invocation returned by
 *        embrHalI2cFsmIsrFinishLocked().
 * @since hal 3.0.0
 */
typedef struct embrHalI2cCompletion
{
    embrHalI2cDoneFn_t cb;
    void              *pCtx;
    embrHalStatus_t    status;
} embrHalI2cCompletion_t;

/* ==== Inline Functions ==================================================== */

/**
 * @brief Initializes @p pFsm to idle with completion callback @p doneCb.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmInit(
    embrHalI2cFsm_t   *pFsm,
    embrHalI2cDoneFn_t doneCb,
    void              *pDoneCtx
)
{
    pFsm->spin       = 0U;
    pFsm->mode       = EMBR_HAL_I2C_MODE_IDLE;
    pFsm->inCallback = 0U;
    pFsm->generation = 0U;
    pFsm->doneCb     = doneCb;
    pFsm->pDoneCtx   = pDoneCtx;
    pFsm->address7   = 0U;
    pFsm->pTx        = NULL;
    pFsm->txLen      = 0U;
    pFsm->txPos      = 0U;
    pFsm->pRx        = NULL;
    pFsm->rxLen      = 0U;
    pFsm->rxPos      = 0U;
    pFsm->phase      = EMBR_HAL_I2C_PHASE_IDLE;
}

/**
 * @brief Acquires the FSM spinlock. Backends must disable local interrupts
 *        before calling this on MCUs.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmLock(
    embrHalI2cFsm_t *pFsm
)
{
    while (embrHalAtomicExchangeU32(&pFsm->spin, 1U) != 0U)
    {
    }
}

/**
 * @brief Releases the FSM spinlock. Backends restore local interrupts after
 *        calling this.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmUnlock(
    embrHalI2cFsm_t *pFsm
)
{
    embrHalAtomicStoreU32Rel(&pFsm->spin, 0U);
}

/**
 * @brief Claims the controller for a blocking transfer. Caller holds lock.
 * @return #EMBR_HAL_OK or #EMBR_HAL_BUSY.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalI2cFsmBeginBlockingLocked(
    embrHalI2cFsm_t *pFsm
)
{
    if (pFsm->mode != EMBR_HAL_I2C_MODE_IDLE)
    {
        return EMBR_HAL_BUSY;
    }
    pFsm->mode  = EMBR_HAL_I2C_MODE_BLOCKING;
    pFsm->phase = EMBR_HAL_I2C_PHASE_IDLE;
    return EMBR_HAL_OK;
}

/**
 * @brief Releases the controller after a blocking transfer. Caller holds lock.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmEndBlockingLocked(
    embrHalI2cFsm_t *pFsm
)
{
    if (pFsm->mode == EMBR_HAL_I2C_MODE_BLOCKING)
    {
        pFsm->mode  = EMBR_HAL_I2C_MODE_IDLE;
        pFsm->phase = EMBR_HAL_I2C_PHASE_IDLE;
    }
}

/**
 * @brief Claims the controller for an interrupt-driven transfer and loads its
 *        parameters. Caller holds lock.
 * @return #EMBR_HAL_OK or #EMBR_HAL_BUSY.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalI2cFsmBeginAsyncLocked(
    embrHalI2cFsm_t *pFsm,
    uint8_t          address7,
    const uint8_t   *pTx,
    uint16_t         txLen,
    uint8_t         *pRx,
    uint16_t         rxLen
)
{
    if (pFsm->mode != EMBR_HAL_I2C_MODE_IDLE)
    {
        return EMBR_HAL_BUSY;
    }
    pFsm->address7 = address7;
    pFsm->pTx      = pTx;
    pFsm->txLen    = txLen;
    pFsm->txPos    = 0U;
    pFsm->pRx      = pRx;
    pFsm->rxLen    = rxLen;
    pFsm->rxPos    = 0U;
    if (txLen > 0U)
    {
        pFsm->phase = EMBR_HAL_I2C_PHASE_TX;
    }
    else if (rxLen > 0U)
    {
        pFsm->phase = EMBR_HAL_I2C_PHASE_RX;
    }
    else
    {
        pFsm->phase = EMBR_HAL_I2C_PHASE_PROBE;
    }
    pFsm->generation++;
    pFsm->mode = EMBR_HAL_I2C_MODE_ACTIVE;
    return EMBR_HAL_OK;
}

/**
 * @brief Finishes an active async transfer from ISR context and captures the
 *        callback to run after unlocking. Caller holds lock.
 *
 * If a callback is captured (`pOut->cb != NULL`), the caller MUST invoke
 * `pOut->cb(pOut->pCtx, pOut->status)` after unlocking and then call
 * embrHalI2cFsmIsrAfterCbLocked() under the lock.
 *
 * @return True if an active transfer was finished; false if already idle or
 *         cancelling.
 * @since hal 3.0.0
 */
static inline bool
embrHalI2cFsmIsrFinishLocked(
    embrHalI2cFsm_t        *pFsm,
    embrHalStatus_t         status,
    embrHalI2cCompletion_t *pOut
)
{
    pOut->cb     = NULL;
    pOut->pCtx   = NULL;
    pOut->status = status;
    if (pFsm->mode != EMBR_HAL_I2C_MODE_ACTIVE)
    {
        return false;
    }
    pFsm->mode  = EMBR_HAL_I2C_MODE_IDLE;
    pFsm->phase = EMBR_HAL_I2C_PHASE_IDLE;
    if (pFsm->doneCb != NULL)
    {
        pFsm->inCallback++;
        pOut->cb   = pFsm->doneCb;
        pOut->pCtx = pFsm->pDoneCtx;
    }
    return true;
}

/**
 * @brief Marks completion of the callback captured by
 *        embrHalI2cFsmIsrFinishLocked(). Caller holds lock.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmIsrAfterCbLocked(
    embrHalI2cFsm_t *pFsm
)
{
    if (pFsm->inCallback > 0U)
    {
        pFsm->inCallback--;
    }
}

/**
 * @brief Step 1 of cancel: transitions to #EMBR_HAL_I2C_MODE_CANCELLING so no
 *        ISR can finish and no concurrent callback can chain a new transfer.
 *        Caller holds lock, then masks/aborts hardware before unlocking.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmBeginCancelLocked(
    embrHalI2cFsm_t *pFsm
)
{
    pFsm->mode  = EMBR_HAL_I2C_MODE_CANCELLING;
    pFsm->phase = EMBR_HAL_I2C_PHASE_IDLE;
    pFsm->generation++;
}

/**
 * @brief Step 2 of cancel: true while a completion callback is still executing
 *        (e.g. on another core). Caller holds lock.
 * @since hal 3.0.0
 */
static inline bool
embrHalI2cFsmIsCallbackActiveLocked(
    const embrHalI2cFsm_t *pFsm
)
{
    return pFsm->inCallback != 0U;
}

/**
 * @brief Step 3 of cancel: transitions from #EMBR_HAL_I2C_MODE_CANCELLING back
 *        to #EMBR_HAL_I2C_MODE_IDLE once hardware is stopped and no callback is
 *        active. Caller holds lock.
 * @since hal 3.0.0
 */
static inline void
embrHalI2cFsmEndCancelLocked(
    embrHalI2cFsm_t *pFsm
)
{
    if (pFsm->mode == EMBR_HAL_I2C_MODE_CANCELLING)
    {
        pFsm->mode  = EMBR_HAL_I2C_MODE_IDLE;
        pFsm->phase = EMBR_HAL_I2C_PHASE_IDLE;
    }
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
