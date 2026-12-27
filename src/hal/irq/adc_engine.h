/**
 * @file adc_engine.h
 * @brief All of `adc.h` that is the same on every chip: time limits, scans, batches and
 *        their callback, 16-bit values, and the order of the pins.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "async_op.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/adc.h>

/* ==== Constants =========================================================== */

/** @brief Bits of a raw value: every chip has 12. */
#define EMBR_HAL_ADC_RAW_BITS (12U)

/* ==== Type Definitions ==================================================== */

/** @brief The converter. Raw values have EMBR_HAL_ADC_RAW_BITS bits. */
typedef struct embrHalAdcPort
{
    const embrHalIrqPort_t *pIrq;
    /** Converts pin number @p index of the config once, polling. */
    embrHalStatus_t (*convert)(
        void     *pHw,
        uint8_t   index,
        uint16_t *pRaw,
        uint32_t  timeoutMs
    );
    /** With the lock held: scans all pins until @p samples raw values are stored. */
    bool (*start)(void *pHw, uint16_t *pRaw, uint32_t samples);
    /** With the lock held: embrHalAsyncPort_t::isOver. */
    bool (*isOver)(void *pHw, embrHalStatus_t *pStatus);
    /** With the lock held: embrHalAsyncPort_t::stop. */
    void (*stop)(void *pHw);
    /** What the full scale means. */
    uint32_t fullScaleMv;
} embrHalAdcPort_t;

/** @brief The values of one embrHalAdcStart(). */
typedef struct embrHalAdcBatch
{
    uint16_t *pValues;
    uint32_t  samples;
} embrHalAdcBatch_t;

/** @brief One ADC. */
typedef struct embrHalAdcEngine
{
    const embrHalAdcPort_t *pPort;
    void                   *pHw;
    embrHalAsyncPort_t      opPort;
    embrHalAsyncOp_t        op;
    uint8_t                 pinCount;
    /** The config's index of the pin that a batch converts n-th. */
    uint8_t            order[EMBR_HAL_ADC_MAX_PINS];
    embrHalAdcBatch_t  running;
    embrHalAdcBatch_t  done; /**< For the callback: another may run already. */
    embrHalAdcDoneFn_t doneCb;
    void              *pDoneCtx;
} embrHalAdcEngine_t;

/* ==== Function Prototypes ================================================= */

/** @brief True if @p pCfg names 1 to EMBR_HAL_ADC_MAX_PINS pins. */
bool embrHalAdcConfigIsValid(const embrHalAdcConfig_t *pCfg);

/**
 * @brief Binds @p pObj to an engine in its storage, the hardware's own struct behind it.
 *        The backend then changes `order` if it scans in another one.
 */
void embrHalAdcEngineBind(
    embrHalAdcObj_t          *pObj,
    embrHalAdcEngine_t       *pEngine,
    const embrHalAdcPort_t   *pPort,
    void                     *pHw,
    const embrHalAdcConfig_t *pCfg
);

/** @brief For the interrupt of a batch. */
void embrHalAdcEngineInterrupt(embrHalAdcEngine_t *pEngine);
