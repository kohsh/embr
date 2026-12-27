/**
 * @file adc.h
 * @brief Portable ADC HAL interface, sample scaling, and interrupt-safe async
 *        scan state machine.
 *
 * Values are scaled to `0 .. 65535` (#EMBR_HAL_ADC_FULL_SCALE) for zero to full
 * scale on every chip, whatever the converter's bit width.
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

/** @brief Most pins one ADC object may scan. @since hal 3.0.0 */
#define EMBR_HAL_ADC_MAX_PINS (8U)

/** @brief Value corresponding to full scale on every chip. @since hal 3.0.0 */
#define EMBR_HAL_ADC_FULL_SCALE (0xFFFFU)

/**
 * @brief Opaque byte storage size for one concrete platform ADC instance.
 * @since hal 3.0.0
 */
#define EMBR_HAL_ADC_STORAGE_SIZE (512U)

/* ==== Types =============================================================== */

/**
 * @brief Completion callback for embrHalAdcStart().
 *
 * Runs in interrupt context when all requested scans have been written to the
 * caller's buffer, or on a hardware error. May call embrHalAdcStart() to start
 * the next batch and embrHalAdcToMillivolts(). Must not call embrHalAdcRead(),
 * embrHalAdcScan(), or embrHalAdcCancel().
 *
 * @since hal 3.0.0
 */
typedef void (*embrHalAdcDoneFn_t)(void *pCtx, embrHalStatus_t status);

/** @brief Operations table for a hardware ADC peripheral. @since hal 3.0.0 */
typedef struct embrHalAdcOps
{
    embrHalStatus_t (*read)(
        void     *pCtx,
        uint8_t   index,
        uint16_t *pValue,
        uint32_t  timeoutMs
    );
    embrHalStatus_t (*scan)(void *pCtx, uint16_t *pValues, uint32_t timeoutMs);
    embrHalStatus_t (*start)(void *pCtx, uint16_t *pValues, uint32_t scans);
    void (*cancel)(void *pCtx);
    uint32_t (*toMillivolts)(void *pCtx, uint16_t value);
} embrHalAdcOps_t;

/**
 * @brief Bound ADC peripheral interface (vtable + backend context).
 * @since hal 3.0.0
 */
typedef struct embrHalAdc
{
    /** Operations vtable. */
    const embrHalAdcOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
    /** Number of configured pins (1 to #EMBR_HAL_ADC_MAX_PINS). */
    uint8_t pinCount;
    EMBR_HAL_LOCK_MEMBER
} embrHalAdc_t;

/**
 * @brief Caller-owned concrete ADC HAL object (interface + opaque storage).
 * @since hal 3.0.0
 */
typedef struct embrHalAdcObj
{
    /** Bound polymorphic interface. */
    embrHalAdc_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_ADC_STORAGE_SIZE];
    EMBR_HAL_LOCK_STORAGE
} embrHalAdcObj_t;

/**
 * @brief Platform-neutral configuration for a hardware ADC unit.
 * @since hal 3.0.0
 */
typedef struct embrHalAdcConfig
{
    /**
     * Hardware ADC unit: `1` for ADC1 (STM32, ESP32), `2` for ADC2 where
     * present, `0` on RP2350 (single ADC).
     */
    uint8_t unit;
    /** Pins to sample, in scan order. Every pin must belong to @p unit. */
    const embrHalPin_t *pPins;
    /** Number of pins in @p pPins (1 to #EMBR_HAL_ADC_MAX_PINS). */
    uint8_t pinCount;
    /** Least sampling time in nanoseconds, for the input source's resistance. */
    uint32_t sampleNs;
    /** Interrupt priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
    /** Optional completion callback for embrHalAdcStart(), run in interrupt. */
    embrHalAdcDoneFn_t doneCb;
    void              *pDoneCtx;
    /** Backend-specific settings, e.g. `embrHalStm32AdcDma_t` on STM32. */
    const void *pBackend;
} embrHalAdcConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory initializing @p pObj in-place via the active
 *        `EMBR_HAL_BACKEND`. Fails if any pin has no channel on `pCfg->unit`.
 * @since hal 3.0.0
 */
bool embrHalAdcCreate(embrHalAdcObj_t *pObj, const embrHalAdcConfig_t *pCfg);

/**
 * @brief Dispatches the ADC peripheral interrupt for @p pObj.
 * @since hal 3.0.0
 */
void embrHalAdcIrqHandler(embrHalAdcObj_t *pObj);

/**
 * @brief Dispatches the ADC DMA interrupt for @p pObj (STM32).
 * @since hal 3.0.0
 */
void embrHalAdcDmaIrqHandler(embrHalAdcObj_t *pObj);

/* ==== Portable Scaling & Timing Helpers =================================== */

/**
 * @brief Scales a @p bits-wide unsigned converter reading @p raw to `0..65535`,
 *        reaching both ends monotonically.
 * @since hal 3.0.0
 */
static inline uint16_t
embrHalAdcScale(
    uint32_t raw,
    uint8_t  bits
)
{
    if (bits == 0U)
    {
        return 0U;
    }
    if (bits > 16U)
    {
        const uint32_t maxWide =
            (bits >= 32U) ? UINT32_MAX : ((UINT32_C(1) << bits) - 1U);
        if (raw >= maxWide)
        {
            return EMBR_HAL_ADC_FULL_SCALE;
        }
        return (uint16_t)((((uint64_t)raw * EMBR_HAL_ADC_FULL_SCALE) +
                           (maxWide / 2U)) /
                          maxWide);
    }
    const uint32_t maxRaw = (UINT32_C(1) << bits) - 1U;
    if (raw >= maxRaw)
    {
        return EMBR_HAL_ADC_FULL_SCALE;
    }
    return (uint16_t)((((uint32_t)raw * EMBR_HAL_ADC_FULL_SCALE) +
                       (maxRaw / 2U)) /
                      maxRaw);
}

/**
 * @brief Converts a scaled `0..65535` reading to millivolts against @p vrefMv.
 * @since hal 3.0.0
 */
static inline uint32_t
embrHalAdcScaleToMillivolts(
    uint16_t value,
    uint32_t vrefMv
)
{
    return (uint32_t)((((uint64_t)value * vrefMv) +
                       (EMBR_HAL_ADC_FULL_SCALE / 2U)) /
                      EMBR_HAL_ADC_FULL_SCALE);
}

/**
 * @brief Picks the first entry in ascending @p pHalfCycles (in half-ADCCLK
 *        ticks) that samples for at least @p sampleNs at @p adcClockHz, or the
 *        last entry if none is long enough.
 * @since hal 3.0.0
 */
static inline size_t
embrHalAdcPickSampleIndex(
    uint32_t        adcClockHz,
    uint32_t        sampleNs,
    const uint16_t *pHalfCycles,
    size_t          count
)
{
    if (pHalfCycles == NULL || count == 0U)
    {
        return 0U;
    }
    if (adcClockHz == 0U || sampleNs == 0U)
    {
        return 0U;
    }
    // Need: (halfCycles / (2 * adcClockHz)) >= (sampleNs / 1e9)
    //   <=> halfCycles * 500_000_000 >= sampleNs * adcClockHz
    const uint64_t need = (uint64_t)sampleNs * adcClockHz;
    for (size_t i = 0U; i < count; ++i)
    {
        if (((uint64_t)pHalfCycles[i] * 500000000ULL) >= need)
        {
            return i;
        }
    }
    return count - 1U;
}

/* ==== Public Inline Interface Wrappers ==================================== */

/**
 * @brief Reads pin @p index (0 to `pinCount - 1`) and scales it to `0..65535`.
 *        From a task only.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalAdcRead(
    const embrHalAdc_t *pAdc,
    uint8_t             index,
    uint16_t           *pValue,
    uint32_t            timeoutMs
)
{
    if (pAdc == NULL || pAdc->pOps == NULL || pAdc->pOps->read == NULL ||
        pValue == NULL || index >= pAdc->pinCount)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pAdc, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pAdc->pOps->read(pAdc->pCtx, index, pValue, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pAdc);
    return status;
}

/**
 * @brief Reads all configured pins in order into @p pValues (`pinCount`
 *        entries). From a task only.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalAdcScan(
    const embrHalAdc_t *pAdc,
    uint16_t           *pValues,
    uint32_t            timeoutMs
)
{
    if (pAdc == NULL || pAdc->pOps == NULL || pAdc->pOps->scan == NULL ||
        pValues == NULL || pAdc->pinCount == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (!EMBR_HAL_LOCK_TAKE(pAdc, timeoutMs))
    {
        return EMBR_HAL_BUSY;
    }
    const embrHalStatus_t status =
        pAdc->pOps->scan(pAdc->pCtx, pValues, timeoutMs);
    EMBR_HAL_LOCK_GIVE(pAdc);
    return status;
}

/**
 * @brief Starts @p scans consecutive scans into @p pValues (`scans * pinCount`
 *        entries) using DMA or interrupts, then invokes `doneCb` from the
 *        interrupt. May be called from a task or from `doneCb` (interrupt).
 * @return #EMBR_HAL_BUSY if a conversion is already running.
 * @since hal 3.0.0
 */
static inline embrHalStatus_t
embrHalAdcStart(
    const embrHalAdc_t *pAdc,
    uint16_t           *pValues,
    uint32_t            scans
)
{
    if (pAdc == NULL || pAdc->pOps == NULL || pValues == NULL || scans == 0U ||
        pAdc->pinCount == 0U || scans > (UINT32_MAX / pAdc->pinCount))
    {
        return EMBR_HAL_INVALID;
    }
    if (pAdc->pOps->start == NULL)
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    return pAdc->pOps->start(pAdc->pCtx, pValues, scans);
}

/**
 * @brief Stops any scan started by embrHalAdcStart(). After this returns,
 *        `doneCb` will not run again from any core. From a task only.
 * @since hal 3.0.0
 */
static inline void
embrHalAdcCancel(
    const embrHalAdc_t *pAdc
)
{
    if (pAdc == NULL || pAdc->pOps == NULL || pAdc->pOps->cancel == NULL ||
        !EMBR_HAL_LOCK_TAKE(pAdc, EMBR_HAL_WAIT_FOREVER))
    {
        return;
    }
    pAdc->pOps->cancel(pAdc->pCtx);
    EMBR_HAL_LOCK_GIVE(pAdc);
}

/**
 * @brief Converts a scaled reading @p value (`0..65535`) to millivolts using
 *        the unit's reference/calibration. Safe from a task or interrupt.
 * @since hal 3.0.0
 */
static inline uint32_t
embrHalAdcToMillivolts(
    const embrHalAdc_t *pAdc,
    uint16_t            value
)
{
    if (pAdc == NULL || pAdc->pOps == NULL || pAdc->pOps->toMillivolts == NULL)
    {
        return 0U;
    }
    return pAdc->pOps->toMillivolts(pAdc->pCtx, value);
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
