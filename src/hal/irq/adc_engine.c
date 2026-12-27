/**
 * @file adc_engine.c
 * @brief `adc.h` on any converter.
 */

/* ==== Application Includes ================================================ */
#include "adc_engine.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static embrHalStatus_t
s_read(void *pCtx, uint8_t index, uint16_t *pValue, uint32_t timeoutMs);
static embrHalStatus_t
s_scan(void *pCtx, uint16_t *pValues, uint32_t timeoutMs);
static embrHalStatus_t s_start(void *pCtx, uint16_t *pValues, uint32_t scans);
static void            s_cancel(void *pCtx);
static uint32_t        s_toMillivolts(void *pCtx, uint16_t value);
static bool            s_opStart(void *pHw, const void *pWhat);
static bool            s_opIsOver(void *pHw, embrHalAsyncDone_t *pDone);
static void            s_opStop(void *pHw);
static void            s_onDone(void *pCtx, embrHalStatus_t status);
static void
s_finish(const embrHalAdcEngine_t *pEngine, const embrHalAdcBatch_t *pBatch);

/* ==== Static Constants ==================================================== */

static const embrHalAdcOps_t kOps = {
    .read         = s_read,
    .scan         = s_scan,
    .start        = s_start,
    .cancel       = s_cancel,
    .toMillivolts = s_toMillivolts,
};

/* ==== Function Implementations ============================================ */

bool
embrHalAdcConfigIsValid
(
    const embrHalAdcConfig_t *pCfg
)
{
    return pCfg != NULL && pCfg->pPins != NULL && pCfg->pinCount != 0U &&
           pCfg->pinCount <= EMBR_HAL_ADC_MAX_PINS;
}

void
embrHalAdcEngineBind
(
    embrHalAdcObj_t          *pObj,
    embrHalAdcEngine_t       *pEngine,
    const embrHalAdcPort_t   *pPort,
    void                     *pHw,
    const embrHalAdcConfig_t *pCfg
)
{
    *pEngine = (embrHalAdcEngine_t){
        .pPort    = pPort,
        .pHw      = pHw,
        .pinCount = pCfg->pinCount,
        .doneCb   = pCfg->doneCb,
        .pDoneCtx = pCfg->pDoneCtx,
        .opPort =
            {
                .pIrq   = pPort->pIrq,
                .start  = s_opStart,
                .isOver = s_opIsOver,
                .stop   = s_opStop,
            },
    };
    for (uint8_t i = 0U; i < EMBR_HAL_ADC_MAX_PINS; ++i)
    {
        pEngine->order[i] = i;
    }
    embrHalAsyncOpInit(&pEngine->op, &pEngine->opPort, pEngine);

    pObj->iface.pOps     = &kOps;
    pObj->iface.pCtx     = pEngine;
    pObj->iface.pinCount = pCfg->pinCount;
    EMBR_HAL_LOCK_BIND(pObj);
}

void
embrHalAdcEngineInterrupt
(
    embrHalAdcEngine_t *pEngine
)
{
    embrHalAsyncOpInterrupt(&pEngine->op);
}

/* ==== Static Function Implementations ===================================== */

static embrHalStatus_t
s_read
(
    void     *pCtx,
    uint8_t   index,
    uint16_t *pValue,
    uint32_t  timeoutMs
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pCtx;
    if (!embrHalAsyncOpBeginBlocking(&pEngine->op))
    {
        return EMBR_HAL_BUSY;
    }
    uint16_t              raw = 0U;
    const embrHalStatus_t status =
        pEngine->pPort->convert(pEngine->pHw, index, &raw, timeoutMs);
    embrHalAsyncOpEndBlocking(&pEngine->op);
    if (status == EMBR_HAL_OK)
    {
        *pValue = embrHalAdcScale(raw, EMBR_HAL_ADC_RAW_BITS);
    }
    return status;
}

static embrHalStatus_t
s_scan
(
    void     *pCtx,
    uint16_t *pValues,
    uint32_t  timeoutMs
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pCtx;
    if (!embrHalAsyncOpBeginBlocking(&pEngine->op))
    {
        return EMBR_HAL_BUSY;
    }
    const uint32_t  startMs = embrHalSystemGetTickMs();
    embrHalStatus_t status  = EMBR_HAL_OK;
    for (uint8_t i = 0U; i < pEngine->pinCount && status == EMBR_HAL_OK; ++i)
    {
        uint32_t leftMs = timeoutMs;
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER)
        {
            const uint32_t goneMs = embrHalSystemGetTickMs() - startMs;
            leftMs = goneMs < timeoutMs ? timeoutMs - goneMs : 0U;
        }
        uint16_t raw = 0U;
        status       = pEngine->pPort->convert(pEngine->pHw, i, &raw, leftMs);
        pValues[i]   = embrHalAdcScale(raw, EMBR_HAL_ADC_RAW_BITS);
    }
    embrHalAsyncOpEndBlocking(&pEngine->op);
    return status;
}

static embrHalStatus_t
s_start
(
    void     *pCtx,
    uint16_t *pValues,
    uint32_t  scans
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pCtx;
    if (scans > (UINT32_MAX / EMBR_HAL_ADC_MAX_PINS))
    {
        return EMBR_HAL_INVALID;
    }
    const embrHalAdcBatch_t batch = {
        .pValues = pValues,
        .samples = scans * pEngine->pinCount,
    };
    return embrHalAsyncOpStart(&pEngine->op, &batch);
}

static void
s_cancel
(
    void *pCtx
)
{
    embrHalAsyncOpCancel(&((embrHalAdcEngine_t *)pCtx)->op);
}

static uint32_t
s_toMillivolts
(
    void    *pCtx,
    uint16_t value
)
{
    return embrHalAdcScaleToMillivolts(
        value, ((const embrHalAdcEngine_t *)pCtx)->pPort->fullScaleMv
    );
}

static bool
s_opStart
(
    void       *pHw,
    const void *pWhat
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pHw;
    pEngine->running            = *(const embrHalAdcBatch_t *)pWhat;
    return pEngine->pPort->start(
        pEngine->pHw, pEngine->running.pValues, pEngine->running.samples
    );
}

static bool
s_opIsOver
(
    void               *pHw,
    embrHalAsyncDone_t *pDone
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pHw;
    if (!pEngine->pPort->isOver(pEngine->pHw, &pDone->status))
    {
        return false;
    }
    pEngine->done   = pEngine->running;
    pDone->callback = s_onDone;
    pDone->pCtx     = pEngine;
    return true;
}

static void
s_opStop
(
    void *pHw
)
{
    const embrHalAdcEngine_t *pEngine = (const embrHalAdcEngine_t *)pHw;
    pEngine->pPort->stop(pEngine->pHw);
}

/** @brief Without the lock: finishing thousands of values takes its time. */
static void
s_onDone
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    embrHalAdcEngine_t *pEngine = (embrHalAdcEngine_t *)pCtx;
    if (status == EMBR_HAL_OK)
    {
        s_finish(pEngine, &pEngine->done);
    }
    if (pEngine->doneCb != NULL)
    {
        pEngine->doneCb(pEngine->pDoneCtx, status);
    }
}

/** @brief Scales each scan's values and puts them in the config's order. */
static void
s_finish
(
    const embrHalAdcEngine_t *pEngine,
    const embrHalAdcBatch_t  *pBatch
)
{
    const uint8_t pins = pEngine->pinCount;
    for (uint32_t at = 0U; at < pBatch->samples; at += pins)
    {
        uint16_t scan[EMBR_HAL_ADC_MAX_PINS] = {0U};
        for (uint8_t i = 0U; i < pins; ++i)
        {
            scan[pEngine->order[i]] =
                embrHalAdcScale(pBatch->pValues[at + i], EMBR_HAL_ADC_RAW_BITS);
        }
        for (uint8_t i = 0U; i < pins; ++i)
        {
            pBatch->pValues[at + i] = scan[i];
        }
    }
}
