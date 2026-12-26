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
        bool            bLoop
    );
    void (*cancel)(void *pCtx);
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
 * The channels of one DAC share the timer that paces them: only one can run, and the
 * other gets #EMBR_HAL_BUSY.
 *
 * May be called from a task or from the `doneCb` completion interrupt to chain
 * the next buffer, and so doesn't take the object's lock. @p pValues must remain valid until `doneCb` fires (one-shot)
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
    return pDac->pOps->start(pDac->pCtx, pValues, count, rateHz, bLoop);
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
