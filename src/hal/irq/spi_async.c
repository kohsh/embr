/**
 * @file spi_async.c
 * @brief SPI transfers in chunks, their callbacks, and cancelling them.
 */

/* ==== Application Includes ================================================ */
#include "spi_async.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static bool s_armNext(embrHalSpiAsync_t *pSpi);
static bool s_advance(embrHalSpiAsync_t *pSpi);
static void s_callBack(
    const embrHalSpiAsync_t *pSpi,
    bool                     bTransmitDma,
    embrHalStatus_t          status
);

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
    };
}

bool
embrHalSpiAsyncBeginBlocking
(
    embrHalSpiAsync_t *pSpi
)
{
    const embrHalIrqPort_t *pIrq  = pSpi->pPort->pIrq;
    const uint32_t          state = pIrq->lock();
    const bool bTaken = embrHalAsyncBegin(&pSpi->gate, EMBR_HAL_ASYNC_BLOCKING);
    pIrq->unlock(state);
    return bTaken;
}

void
embrHalSpiAsyncEndBlocking
(
    embrHalSpiAsync_t *pSpi
)
{
    const embrHalIrqPort_t *pIrq  = pSpi->pPort->pIrq;
    const uint32_t          state = pIrq->lock();
    embrHalAsyncEnd(&pSpi->gate);
    pIrq->unlock(state);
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
    const embrHalIrqPort_t *pIrq   = pSpi->pPort->pIrq;
    embrHalStatus_t         status = EMBR_HAL_BUSY;
    const uint32_t          state  = pIrq->lock();
    if (embrHalAsyncBegin(&pSpi->gate, EMBR_HAL_ASYNC_RUNNING))
    {
        pSpi->left         = *pAll;
        pSpi->maxChunk     = maxChunk;
        pSpi->bTransmitDma = bTransmitDma;
        status             = EMBR_HAL_OK;
        if (!s_armNext(pSpi))
        {
            embrHalAsyncEnd(&pSpi->gate);
            status = EMBR_HAL_ERROR;
        }
    }
    pIrq->unlock(state);
    return status;
}

void
embrHalSpiAsyncInterrupt
(
    embrHalSpiAsync_t *pSpi
)
{
    const embrHalIrqPort_t *pIrq   = pSpi->pPort->pIrq;
    embrHalStatus_t         status = EMBR_HAL_OK;
    bool                    bOver  = false;

    uint32_t state = pIrq->lock();
    // The hardware is asked with the lock held: a cancel on the other core could else
    // start another transfer in between, which this would then take for finished.
    if (pSpi->pPort->takeDone(pSpi->pHw, &status) &&
        pSpi->gate.mode == EMBR_HAL_ASYNC_RUNNING)
    {
        bOver = status != EMBR_HAL_OK || !s_advance(pSpi);
        if (!bOver && !s_armNext(pSpi))
        {
            status = EMBR_HAL_ERROR;
            bOver  = true;
        }
        bOver = bOver && embrHalAsyncFinish(&pSpi->gate);
    }
    const bool bTransmitDma =
        pSpi->bTransmitDma; // The callback may start another
    pIrq->unlock(state);
    if (!bOver)
    {
        return;
    }

    s_callBack(pSpi, bTransmitDma, status);

    state = pIrq->lock();
    embrHalAsyncCalledBack(&pSpi->gate);
    pIrq->unlock(state);
}

void
embrHalSpiAsyncCancel
(
    embrHalSpiAsync_t *pSpi
)
{
    const embrHalIrqPort_t *pIrq  = pSpi->pPort->pIrq;
    uint32_t                state = pIrq->lock();
    if (embrHalAsyncCancelBegin(&pSpi->gate))
    {
        pSpi->pPort->stop(pSpi->pHw);
        while (embrHalAsyncIsCallingBack(&pSpi->gate))
        {
            pIrq->unlock(state);
            state = pIrq->lock();
        }
        embrHalAsyncCancelEnd(&pSpi->gate);
    }
    pIrq->unlock(state);
}

/* ==== Static Function Implementations ===================================== */

/** @brief The length of the chunk at the front of what is left. */
static inline uint32_t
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

static void
s_callBack
(
    const embrHalSpiAsync_t *pSpi,
    bool                     bTransmitDma,
    embrHalStatus_t          status
)
{
    if (bTransmitDma)
    {
        if (pSpi->txCpltCb != NULL)
        {
            pSpi->txCpltCb(pSpi->pTxCpltCtx);
        }
    }
    else if (pSpi->doneCb != NULL)
    {
        pSpi->doneCb(pSpi->pDoneCtx, status);
    }
}
