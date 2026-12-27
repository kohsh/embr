/**
 * @file async_op.c
 * @brief Starting, ending and cancelling what the hardware does by itself.
 */

/* ==== Application Includes ================================================ */
#include "async_op.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Function Implementations ============================================ */

void
embrHalAsyncOpInit
(
    embrHalAsyncOp_t         *pOp,
    const embrHalAsyncPort_t *pPort,
    void                     *pHw
)
{
    *pOp = (embrHalAsyncOp_t){.pPort = pPort, .pHw = pHw};
}

bool
embrHalAsyncOpBeginBlocking
(
    embrHalAsyncOp_t *pOp
)
{
    const embrHalIrqPort_t *pIrq  = pOp->pPort->pIrq;
    const uint32_t          state = pIrq->lock();
    const bool bTaken = embrHalAsyncBegin(&pOp->gate, EMBR_HAL_ASYNC_BLOCKING);
    pIrq->unlock(state);
    return bTaken;
}

void
embrHalAsyncOpEndBlocking
(
    embrHalAsyncOp_t *pOp
)
{
    const embrHalIrqPort_t *pIrq  = pOp->pPort->pIrq;
    const uint32_t          state = pIrq->lock();
    embrHalAsyncEnd(&pOp->gate);
    pIrq->unlock(state);
}

embrHalStatus_t
embrHalAsyncOpStart
(
    embrHalAsyncOp_t *pOp,
    const void       *pWhat
)
{
    const embrHalIrqPort_t *pIrq   = pOp->pPort->pIrq;
    embrHalStatus_t         status = EMBR_HAL_BUSY;
    const uint32_t          state  = pIrq->lock();
    if (embrHalAsyncBegin(&pOp->gate, EMBR_HAL_ASYNC_RUNNING))
    {
        status = EMBR_HAL_OK;
        if (!pOp->pPort->start(pOp->pHw, pWhat))
        {
            embrHalAsyncEnd(&pOp->gate);
            status = EMBR_HAL_ERROR;
        }
    }
    pIrq->unlock(state);
    return status;
}

void
embrHalAsyncOpInterrupt
(
    embrHalAsyncOp_t *pOp
)
{
    const embrHalIrqPort_t *pIrq = pOp->pPort->pIrq;
    embrHalAsyncDone_t      done = {.status = EMBR_HAL_OK};

    uint32_t state = pIrq->lock();
    // The hardware is asked with the lock held: a cancel on the other core could else
    // start another one in between, which this would then take for finished.
    const bool bOver = pOp->gate.mode == EMBR_HAL_ASYNC_RUNNING &&
                       pOp->pPort->isOver(pOp->pHw, &done) &&
                       embrHalAsyncFinish(&pOp->gate);
    pIrq->unlock(state);
    if (!bOver)
    {
        return;
    }

    if (done.callback != NULL)
    {
        done.callback(done.pCtx, done.status);
    }

    state = pIrq->lock();
    embrHalAsyncCalledBack(&pOp->gate);
    pIrq->unlock(state);
}

void
embrHalAsyncOpCancel
(
    embrHalAsyncOp_t *pOp
)
{
    const embrHalIrqPort_t *pIrq  = pOp->pPort->pIrq;
    uint32_t                state = pIrq->lock();
    if (embrHalAsyncCancelBegin(&pOp->gate))
    {
        pOp->pPort->stop(pOp->pHw);
        while (embrHalAsyncIsCallingBack(&pOp->gate))
        {
            pIrq->unlock(state);
            state = pIrq->lock();
        }
        embrHalAsyncCancelEnd(&pOp->gate);
    }
    pIrq->unlock(state);
}
