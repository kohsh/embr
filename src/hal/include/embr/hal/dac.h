/**
 * @file dac.h
 * @brief Portable Digital-to-Analog Converter (DAC) HAL interface, with
 *        immediate writes and timer-paced DMA waveform output.
 *
 * Values span `0` to `65535` (#EMBR_HAL_DAC_FULL_SCALE) for full scale;
 * backends with narrower hardware resolution (such as the 12-bit STM32G474
 * DAC) map the upper bits without requiring caller conversion.
 *
 * Supported on STM32G474. Chips without a DAC return #EMBR_HAL_UNSUPPORTED
 * (and embrHalDacCreate() returns false).
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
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

/** @brief Opaque byte storage size for one concrete DAC backend instance. @since hal 3.0.0 */
#define EMBR_HAL_DAC_STORAGE_SIZE (256U)

/** @brief Full-scale 16-bit DAC sample value. @since hal 3.0.0 */
#define EMBR_HAL_DAC_FULL_SCALE (0xFFFFU)

/* State bits for portable embrHalDacState_t. */
#define EMBR_HAL_DAC_ST_RUNNING   (1U << 0U) /**< DMA + timer active. */
#define EMBR_HAL_DAC_ST_IN_ISR    (1U << 1U) /**< Inside DMA completion ISR. */
#define EMBR_HAL_DAC_ST_CANCELING (1U << 2U) /**< Cancel in progress. */
#define EMBR_HAL_DAC_ST_RESTARTED (1U << 3U) /**< Re-started from doneCb. */

/* ==== Types =============================================================== */

/**
 * @brief Called in the DMA completion interrupt when a one-shot waveform
 *        finishes or a looping waveform completes a cycle.
 *
 * May call embrHalDacStart() to chain the next buffer, or OS FromISR wake-up
 * primitives. Must not block or call embrHalDacCancel() or embrHalDacWrite().
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalDacDoneFn_t)(void *pCtx);

/** @brief Platform-neutral configuration for one DAC output channel. @since hal 3.0.0 */
typedef struct embrHalDacConfig
{
    /** Analog output pin (e.g. PA4 or PA5 on STM32G474). */
    embrHalPin_t pin;
    /** DMA interrupt priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
    /** Optional backend-specific config (e.g. `embrHalStm32Dma_t *` on STM32G4; NULL uses default). */
    const void        *pBackend;
    embrHalDacDoneFn_t doneCb;
    void              *pDoneCtx;
} embrHalDacConfig_t;

/** @brief Operations table for a DAC backend. @since hal 3.0.0 */
typedef struct embrHalDacOps
{
    embrHalStatus_t (*write)(void *pCtx, uint16_t value);
    embrHalStatus_t (*start)(
        void           *pCtx,
        const uint16_t *pValues,
        uint32_t        count,
        uint32_t        rateHz,
        bool            bLoop,
        bool            bFromIsr
    );
    void (*cancel)(void *pCtx);
    /** True when currently executing inside the DAC completion ISR. */
    bool (*inIsr)(void *pCtx);
} embrHalDacOps_t;

/** @brief Bound DAC interface (vtable + backend context). @since hal 3.0.0 */
typedef struct embrHalDac
{
    const embrHalDacOps_t *pOps;
    void                  *pCtx;
    EMBR_HAL_LOCK_MEMBER
} embrHalDac_t;

/** @brief Caller-owned concrete DAC HAL object (interface + fixed storage). @since hal 3.0.0 */
typedef struct embrHalDacObj
{
    embrHalDac_t iface;
    alignas(8) uint8_t storage[EMBR_HAL_DAC_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalDacObj_t;

/**
 * @brief Portable atomic transfer/quiesce state machine shared between task
 *        calls (`start`, `write`, `cancel`) and the DMA completion ISR.
 * @since hal 3.0.0
 */
typedef struct embrHalDacState
{
    volatile uint32_t flags;
} embrHalDacState_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes @p pObj in place for the DAC channel on `pCfg->pin`.
 *        From a task only.
 * @return False if the pin has no DAC channel or the chip has no DAC.
 * @since hal 3.0.0
 */
bool embrHalDacCreate(embrHalDacObj_t *pObj, const embrHalDacConfig_t *pCfg);

/**
 * @brief Dispatches the DAC DMA channel interrupt for @p pObj.
 *        From an interrupt only.
 * @since hal 3.0.0
 */
void embrHalDacDmaIrqHandler(embrHalDacObj_t *pObj);

/* ==== Portable Helpers: ISR-Shared Transfer State Machine ================= */

/** @brief Initializes @p pState to idle. @since hal 3.0.0 */
static inline void
embrHalDacStateInit(
    embrHalDacState_t *pState
)
{
    if (pState != NULL)
    {
        embrHalAtomicStoreU32Rel(&pState->flags, 0U);
    }
}

/** @brief True if no DMA waveform or completion ISR is active. @since hal 3.0.0 */
static inline bool
embrHalDacStateIsIdle(
    const embrHalDacState_t *pState
)
{
    return pState != NULL && embrHalAtomicLoadU32Acq(&pState->flags) == 0U;
}

/**
 * @brief Reserves the DAC for a new DMA waveform transfer.
 *
 * When @p bFromIsr is true (chaining from `doneCb`), marks `RESTARTED` unless
 * cancellation is in progress. When false (from a task), transitions
 * `IDLE -> RUNNING` or returns #EMBR_HAL_BUSY.
 *
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalDacStateBeginStart(
    embrHalDacState_t *pState,
    bool               bFromIsr
)
{
    if (pState == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (bFromIsr)
    {
        const uint32_t cur = embrHalAtomicLoadU32Acq(&pState->flags);
        if ((cur & EMBR_HAL_DAC_ST_CANCELING) != 0U)
        {
            return EMBR_HAL_CANCELLED;
        }
        if ((cur & EMBR_HAL_DAC_ST_IN_ISR) == 0U ||
            (cur & EMBR_HAL_DAC_ST_RESTARTED) != 0U)
        {
            return EMBR_HAL_BUSY;
        }
        const uint32_t prev = embrHalAtomicFetchOrU32(
            &pState->flags, EMBR_HAL_DAC_ST_RUNNING | EMBR_HAL_DAC_ST_RESTARTED
        );
        if ((prev & EMBR_HAL_DAC_ST_CANCELING) != 0U)
        {
            return EMBR_HAL_CANCELLED;
        }
        return EMBR_HAL_OK;
    }

    if (embrHalAtomicLoadU32Acq(&pState->flags) != 0U)
    {
        return EMBR_HAL_BUSY;
    }
    const uint32_t prev =
        embrHalAtomicFetchOrU32(&pState->flags, EMBR_HAL_DAC_ST_RUNNING);
    if (prev != 0U)
    {
        return EMBR_HAL_BUSY;
    }
    return EMBR_HAL_OK;
}

/** @brief Rolls back embrHalDacStateBeginStart() if hardware setup fails. @since hal 3.0.0 */
static inline void
embrHalDacStateAbortStart(
    embrHalDacState_t *pState,
    bool               bFromIsr
)
{
    if (pState == NULL)
    {
        return;
    }
    if (!bFromIsr)
    {
        embrHalAtomicStoreU32Rel(&pState->flags, 0U);
    }
}

/**
 * @brief Enters the DMA completion ISR section.
 * @return True if `doneCb` may run (caller MUST call embrHalDacStateIsrExit());
 *         false if canceled or idle.
 * @since hal 3.0.0
 */
static inline bool
embrHalDacStateIsrEnter(
    embrHalDacState_t *pState
)
{
    const uint32_t prev =
        embrHalAtomicFetchOrU32(&pState->flags, EMBR_HAL_DAC_ST_IN_ISR);
    if ((prev & EMBR_HAL_DAC_ST_CANCELING) != 0U ||
        (prev & EMBR_HAL_DAC_ST_RUNNING) == 0U)
    {
        // CancelBegin ran before IsrEnter (so CancelWait is not spinning), or
        // the DAC is already idle: clear IN_ISR without resurrecting CANCELING.
        embrHalAtomicStoreU32Rel(&pState->flags, 0U);
        return false;
    }
    return true;
}

/**
 * @brief Leaves the DMA completion ISR section after `doneCb` returns.
 * @return True if the DAC remains running (looping or chained from `doneCb`),
 *         false if it is now idle or canceling.
 * @since hal 3.0.0
 */
static inline bool
embrHalDacStateIsrExit(
    embrHalDacState_t *pState,
    bool               bLoop
)
{
    const uint32_t cur = embrHalAtomicLoadU32Acq(&pState->flags);
    const bool     bKeepRunning =
        bLoop || ((cur & EMBR_HAL_DAC_ST_RESTARTED) != 0U);
    const uint32_t next = bKeepRunning ? EMBR_HAL_DAC_ST_RUNNING : 0U;
    const uint32_t prev = embrHalAtomicExchangeU32(&pState->flags, next);
    if ((prev & EMBR_HAL_DAC_ST_CANCELING) != 0U)
    {
        // Publish final CANCELING (IN_ISR=0) so CancelWait() can proceed.
        embrHalAtomicStoreU32Rel(&pState->flags, EMBR_HAL_DAC_ST_CANCELING);
        return false;
    }
    return bKeepRunning;
}

/**
 * @brief Step 1 of task-side cancel (call after disabling DMA IRQ): blocks
 *        future callbacks and reports whether an ISR is currently inside
 *        `doneCb`.
 * @return True if embrHalDacStateCancelWait() must spin for the active ISR.
 * @since hal 3.0.0
 */
static inline bool
embrHalDacStateCancelBegin(
    embrHalDacState_t *pState
)
{
    const uint32_t prev =
        embrHalAtomicFetchOrU32(&pState->flags, EMBR_HAL_DAC_ST_CANCELING);
    return (prev & EMBR_HAL_DAC_ST_IN_ISR) != 0U;
}

/** @brief Step 2 of task-side cancel: waits for the active ISR to reach Exit(). @since hal 3.0.0 */
static inline void
embrHalDacStateCancelWait(
    const embrHalDacState_t *pState
)
{
    while (embrHalAtomicLoadU32Acq(&pState->flags) != EMBR_HAL_DAC_ST_CANCELING)
    {
    }
}

/** @brief Step 3 of task-side cancel: returns the state machine to IDLE. @since hal 3.0.0 */
static inline void
embrHalDacStateCancelEnd(
    embrHalDacState_t *pState
)
{
    embrHalAtomicStoreU32Rel(&pState->flags, 0U);
}

/* ==== Public Inline Interface Wrappers ==================================== */

/**
 * @brief Writes one 16-bit full-scale sample (`0`..`65535`) immediately.
 *        From a task only; returns #EMBR_HAL_BUSY if a DMA waveform is running.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalDacWrite(
    const embrHalDac_t *pDac,
    uint16_t            value
)
{
    if (pDac == NULL || pDac->pOps == NULL || pDac->pOps->write == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pDac, EMBR_HAL_WAIT_FOREVER))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status = pDac->pOps->write(pDac->pCtx, value);
    EMBR_HAL_LOCK_GIVE(pDac);
    return status;
}

/**
 * @brief Starts a timer-paced DMA waveform from @p pValues (`count` samples at
 *        @p rateHz, looping if @p bLoop is true).
 *
 * May be called from a task or from the `doneCb` completion interrupt to chain
 * the next buffer. @p pValues must remain valid until `doneCb` fires (one-shot)
 * or embrHalDacCancel() returns.
 *
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalDacStart(
    const embrHalDac_t *pDac,
    const uint16_t     *pValues,
    uint32_t            count,
    uint32_t            rateHz,
    bool                bLoop
)
{
    if (pDac == NULL || pDac->pOps == NULL || pDac->pOps->start == NULL ||
        pValues == NULL || count == 0U || rateHz == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    const bool bFromIsr =
        (pDac->pOps->inIsr != NULL) && pDac->pOps->inIsr(pDac->pCtx);
    if (!bFromIsr && !EMBR_HAL_LOCK_TAKE(pDac, 0U))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pDac->pOps->start(pDac->pCtx, pValues, count, rateHz, bLoop, bFromIsr);
    if (!bFromIsr)
    {
        EMBR_HAL_LOCK_GIVE(pDac);
    }
    return status;
}

/**
 * @brief Stops any running DMA waveform and waits for any active completion
 *        interrupt to finish so `doneCb` will not run after this returns.
 *        From a task only.
 * @since hal 3.0.0
 */
static inline void
embrHalDacCancel(
    const embrHalDac_t *pDac
)
{
    if (pDac == NULL || pDac->pOps == NULL || pDac->pOps->cancel == NULL)
    {
        return;
    }
    if (!EMBR_HAL_LOCK_TAKE(pDac, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pDac->pOps->cancel(pDac->pCtx);
    EMBR_HAL_LOCK_GIVE(pDac);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
