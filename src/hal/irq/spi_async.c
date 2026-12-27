/**
 * @file spi_async.c
 * @brief SPI transfers in chunks, and which of the two callbacks they end with.
 */

/* ==== Application Includes ================================================ */
#include "spi_async.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Types ====================================================== */

/** @brief What embrHalSpiAsyncStart() was asked for. */
typedef struct spiRequest
{
    const embrHalSpiChunk_t *pAll;
    uint32_t                 maxChunk;
    bool                     bTransmitDma;
} spiRequest_t;

/* ==== Forward Declarations ================================================ */

static bool     s_opStart(void *pHw, const void *pWhat);
static bool     s_opIsOver(void *pHw, embrHalAsyncDone_t *pDone);
static void     s_opStop(void *pHw);
static void     s_onTransmitDma(void *pCtx, embrHalStatus_t status);
static bool     s_armNext(embrHalSpiAsync_t *pSpi);
static bool     s_advance(embrHalSpiAsync_t *pSpi);
static uint32_t s_chunkLen(const embrHalSpiAsync_t *pSpi);

/* ==== Function Implementations ============================================ */

void
embrHalSpiAsyncInit
(
    embrHalSpiAsync_t           *pSpi,
    const embrHalSpiAsyncPort_t *pPort,
    void                        *pHw,
    const embrHalSpiConfig_t    *pCfg
)
{
    *pSpi = (embrHalSpiAsync_t){
        .pPort      = pPort,
        .pHw        = pHw,
        .doneCb     = pCfg->doneCb,
        .pDoneCtx   = pCfg->pDoneCtx,
        .txCpltCb   = pCfg->txCpltCb,
        .pTxCpltCtx = pCfg->pTxCpltCtx,
        .opPort =
            {
                .pIrq   = pPort->pIrq,
                .start  = s_opStart,
                .isOver = s_opIsOver,
                .stop   = s_opStop,
            },
    };
    embrHalAsyncOpInit(&pSpi->op, &pSpi->opPort, pSpi);
}

bool
embrHalSpiAsyncBeginBlocking
(
    embrHalSpiAsync_t *pSpi
)
{
    return embrHalAsyncOpBeginBlocking(&pSpi->op);
}

void
embrHalSpiAsyncEndBlocking
(
    embrHalSpiAsync_t *pSpi
)
{
    embrHalAsyncOpEndBlocking(&pSpi->op);
}

embrHalStatus_t
embrHalSpiAsyncStart
(
    embrHalSpiAsync_t       *pSpi,
    const embrHalSpiChunk_t *pAll,
    uint32_t                 maxChunk,
    bool                     bTransmitDma
)
{
    const spiRequest_t request = {
        .pAll         = pAll,
        .maxChunk     = maxChunk,
        .bTransmitDma = bTransmitDma,
    };
    return embrHalAsyncOpStart(&pSpi->op, &request);
}

void
embrHalSpiAsyncInterrupt
(
    embrHalSpiAsync_t *pSpi
)
{
    embrHalAsyncOpInterrupt(&pSpi->op);
}

void
embrHalSpiAsyncCancel
(
    embrHalSpiAsync_t *pSpi
)
{
    embrHalAsyncOpCancel(&pSpi->op);
}

/* ==== Static Function Implementations ===================================== */

static bool
s_opStart
(
    void       *pHw,
    const void *pWhat
)
{
    embrHalSpiAsync_t  *pSpi     = (embrHalSpiAsync_t *)pHw;
    const spiRequest_t *pRequest = (const spiRequest_t *)pWhat;
    pSpi->left                   = *pRequest->pAll;
    pSpi->maxChunk               = pRequest->maxChunk;
    pSpi->bTransmitDma           = pRequest->bTransmitDma;
    return s_armNext(pSpi);
}

static bool
s_opIsOver
(
    void               *pHw,
    embrHalAsyncDone_t *pDone
)
{
    embrHalSpiAsync_t *pSpi = (embrHalSpiAsync_t *)pHw;
    if (!pSpi->pPort->takeDone(pSpi->pHw, &pDone->status))
    {
        return false;
    }
    if (pDone->status == EMBR_HAL_OK && s_advance(pSpi))
    {
        if (s_armNext(pSpi))
        {
            return false;
        }
        pDone->status = EMBR_HAL_ERROR;
    }
    // The end of embrHalSpiTransmitDma() has another callback, without a status.
    pDone->callback = pSpi->bTransmitDma ? s_onTransmitDma : pSpi->doneCb;
    pDone->pCtx     = pSpi->bTransmitDma ? pSpi : pSpi->pDoneCtx;
    return true;
}

static void
s_opStop
(
    void *pHw
)
{
    const embrHalSpiAsync_t *pSpi = (const embrHalSpiAsync_t *)pHw;
    pSpi->pPort->stop(pSpi->pHw);
}

static void
s_onTransmitDma
(
    void           *pCtx,
    embrHalStatus_t status
)
{
    (void)status;
    const embrHalSpiAsync_t *pSpi = (const embrHalSpiAsync_t *)pCtx;
    if (pSpi->txCpltCb != NULL)
    {
        pSpi->txCpltCb(pSpi->pTxCpltCtx);
    }
}

/** @brief The length of the chunk at the front of what is left. */
static uint32_t
s_chunkLen
(
    const embrHalSpiAsync_t *pSpi
)
{
    return pSpi->left.len > pSpi->maxChunk ? pSpi->maxChunk : pSpi->left.len;
}

static bool
s_armNext
(
    embrHalSpiAsync_t *pSpi
)
{
    embrHalSpiChunk_t chunk = pSpi->left;
    chunk.len               = s_chunkLen(pSpi);
    return pSpi->pPort->arm(pSpi->pHw, &chunk);
}

/** @brief Takes the chunk that is over off the front. False if it was the last. */
static bool
s_advance
(
    embrHalSpiAsync_t *pSpi
)
{
    const uint32_t len  = s_chunkLen(pSpi);
    pSpi->left.len     -= len;
    if (pSpi->left.pTx != NULL)
    {
        pSpi->left.pTx += len;
    }
    if (pSpi->left.pRx != NULL)
    {
        pSpi->left.pRx += len;
    }
    return pSpi->left.len != 0U;
}
