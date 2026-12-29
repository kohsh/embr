/**
 * @file uart_engine.c
 * @brief Sending from memory and receiving into a ring, on any UART.
 */

/* ==== Application Includes ================================================ */
#include "uart_engine.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

/** @brief Bytes copied out in one go: how long embrHalUartReceive() keeps interrupts off. */
#define COPY_BYTES 32U

/* ==== Internal Types ====================================================== */

/** @brief What the general engine is told to start. */
typedef struct uartTransfer
{
    const uint8_t *pData;
    uint8_t       *pRing;
    uint16_t       len;
} uartTransfer_t;

/* ==== Forward Declarations ================================================ */

static bool s_engineTxStart(void *pHw, const void *pWhat);
static bool s_engineTxIsOver(void *pHw, embrHalAsyncDone_t *pDone);
static void s_engineTxStop(void *pHw);
static bool s_engineRxStart(void *pHw, const void *pWhat);
static bool s_engineRxIsOver(void *pHw, embrHalAsyncDone_t *pDone);
static void s_engineRxStop(void *pHw);
static void s_engineRxCount(embrHalUartEngine_t *pEngine, uint32_t bytes);
static void s_engineRxSync(embrHalUartEngine_t *pEngine, bool bAll);
static uint16_t
s_engineRxCopy(embrHalUartEngine_t *pEngine, uint8_t *pOut, uint16_t max);

/* ==== Function Implementations ============================================ */

void
embrHalUartEngineInit
(
    embrHalUartEngine_t       *pEngine,
    const embrHalUartPort_t   *pPort,
    const embrHalUartConfig_t *pCfg
)
{
    *pEngine = (embrHalUartEngine_t){
        .pPort = pPort,
        .txPort =
            {
                .pIrq   = pPort->pIrq,
                .start  = s_engineTxStart,
                .isOver = s_engineTxIsOver,
                .stop   = s_engineTxStop,
            },
        .rxPort =
            {
                .pIrq   = pPort->pIrq,
                .start  = s_engineRxStart,
                .isOver = s_engineRxIsOver,
                .stop   = s_engineRxStop,
            },
        .txDoneCb  = pCfg->txDoneCb,
        .rxReadyCb = pCfg->rxReadyCb,
        .pCbCtx    = pCfg->pCbCtx,
    };
    embrHalAsyncOpInit(&pEngine->tx, &pEngine->txPort, pEngine);
    embrHalAsyncOpInit(&pEngine->rx, &pEngine->rxPort, pEngine);
}

void
embrHalUartEngineStore
(
    embrHalUartEngine_t *pEngine,
    uint8_t              byte
)
{
    pEngine->pRing[pEngine->head] = byte;
    s_engineRxCount(pEngine, 1U);
}

void
embrHalUartEngineTxInterrupt
(
    embrHalUartEngine_t *pEngine
)
{
    embrHalAsyncOpInterrupt(&pEngine->tx);
}

void
embrHalUartEngineRxInterrupt
(
    embrHalUartEngine_t *pEngine,
    bool                 bPause
)
{
    const embrHalIrqPort_t *pIrq  = pEngine->pPort->pIrq;
    uint32_t                state = pIrq->lock();
    s_engineRxSync(pEngine, bPause);
    const bool bReady =
        pEngine->used != 0U &&
        (bPause || pEngine->used >= (pEngine->ringBytes / 2U)) &&
        embrHalAsyncPass(&pEngine->rx.gate);
    pIrq->unlock(state);
    if (!bReady)
    {
        return;
    }

    if (pEngine->rxReadyCb != NULL)
    {
        pEngine->rxReadyCb(pEngine->pCbCtx);
    }

    state = pIrq->lock();
    embrHalAsyncCalledBack(&pEngine->rx.gate);
    pIrq->unlock(state);
}

bool
embrHalUartEngineIsReceiving
(
    const embrHalUartEngine_t *pEngine
)
{
    const embrHalIrqPort_t *pIrq  = pEngine->pPort->pIrq;
    const uint32_t          state = pIrq->lock();
    const bool bReceiving = pEngine->rx.gate.mode == EMBR_HAL_ASYNC_RUNNING;
    pIrq->unlock(state);
    return bReceiving;
}

bool
embrHalUartEngineBeginTransmit
(
    embrHalUartEngine_t *pEngine
)
{
    return embrHalAsyncOpBeginBlocking(&pEngine->tx);
}

void
embrHalUartEngineEndTransmit
(
    embrHalUartEngine_t *pEngine
)
{
    embrHalAsyncOpEndBlocking(&pEngine->tx);
}

embrHalStatus_t
embrHalUartEngineStartTransmit
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    embrHalUartEngine_t *pEngine = (embrHalUartEngine_t *)pCtx;
    const uartTransfer_t what    = {.pData = pData, .len = len};
    return embrHalAsyncOpStart(&pEngine->tx, &what);
}

void
embrHalUartEngineCancelTransmit
(
    void *pCtx
)
{
    embrHalAsyncOpCancel(&((embrHalUartEngine_t *)pCtx)->tx);
}

embrHalStatus_t
embrHalUartEngineStartReceive
(
    void    *pCtx,
    uint8_t *pRing,
    uint16_t ringBytes
)
{
    embrHalUartEngine_t *pEngine = (embrHalUartEngine_t *)pCtx;
    const uartTransfer_t what    = {.pRing = pRing, .len = ringBytes};
    return embrHalAsyncOpStart(&pEngine->rx, &what);
}

uint16_t
embrHalUartEngineReceive
(
    void    *pCtx,
    uint8_t *pOut,
    uint16_t max
)
{
    embrHalUartEngine_t    *pEngine = (embrHalUartEngine_t *)pCtx;
    const embrHalIrqPort_t *pIrq    = pEngine->pPort->pIrq;
    uint16_t                taken   = 0U;
    uint16_t                piece   = 0U;
    do
    {
        const uint16_t left  = (uint16_t)(max - taken);
        const uint32_t state = pIrq->lock();
        piece                = s_engineRxCopy(
            pEngine, &pOut[taken], left < COPY_BYTES ? left : COPY_BYTES
        );
        pIrq->unlock(state);
        taken = (uint16_t)(taken + piece);
    } while (piece != 0U && taken < max);
    return taken;
}

bool
embrHalUartEngineTakeOverrun
(
    void *pCtx
)
{
    embrHalUartEngine_t    *pEngine  = (embrHalUartEngine_t *)pCtx;
    const embrHalIrqPort_t *pIrq     = pEngine->pPort->pIrq;
    const uint32_t          state    = pIrq->lock();
    const bool              bOverrun = pEngine->bOverrun;
    pEngine->bOverrun                = false;
    pIrq->unlock(state);
    return bOverrun;
}

void
embrHalUartEngineStopReceive
(
    void *pCtx
)
{
    embrHalAsyncOpCancel(&((embrHalUartEngine_t *)pCtx)->rx);
}

/* ==== Static Functions: Sending =========================================== */

static bool
s_engineTxStart
(
    void       *pHw,
    const void *pWhat
)
{
    const embrHalUartEngine_t *pEngine   = (const embrHalUartEngine_t *)pHw;
    const uartTransfer_t      *pTransfer = (const uartTransfer_t *)pWhat;
    return pEngine->pPort->txStart(pHw, pTransfer->pData, pTransfer->len);
}

static bool
s_engineTxIsOver
(
    void               *pHw,
    embrHalAsyncDone_t *pDone
)
{
    const embrHalUartEngine_t *pEngine = (const embrHalUartEngine_t *)pHw;
    pDone->callback                    = pEngine->txDoneCb;
    pDone->pCtx                        = pEngine->pCbCtx;
    return pEngine->pPort->txIsOver(pHw, &pDone->status);
}

static void
s_engineTxStop
(
    void *pHw
)
{
    ((const embrHalUartEngine_t *)pHw)->pPort->txStop(pHw);
}

/* ==== Static Functions: Receiving ========================================= */

static bool
s_engineRxStart
(
    void       *pHw,
    const void *pWhat
)
{
    embrHalUartEngine_t  *pEngine   = (embrHalUartEngine_t *)pHw;
    const uartTransfer_t *pTransfer = (const uartTransfer_t *)pWhat;
    pEngine->pRing                  = pTransfer->pRing;
    pEngine->ringBytes              = pTransfer->len;
    pEngine->head                   = 0U;
    pEngine->used                   = 0U;
    pEngine->bOverrun               = false;
    return pEngine->pPort->rxStart(pHw, pEngine->pRing, pEngine->ringBytes);
}

/** @brief Receiving goes on until it is stopped. */
static bool
s_engineRxIsOver
(
    void               *pHw,
    embrHalAsyncDone_t *pDone
)
{
    (void)pHw;
    (void)pDone;
    return false;
}

static void
s_engineRxStop
(
    void *pHw
)
{
    embrHalUartEngine_t *pEngine = (embrHalUartEngine_t *)pHw;
    pEngine->pPort->rxStop(pHw);
    pEngine->used = 0U; // The ring is the caller's again
}

/** @brief @p bytes more are in the ring. Those that didn't fit replaced the oldest. */
static void
s_engineRxCount
(
    embrHalUartEngine_t *pEngine,
    uint32_t             bytes
)
{
    pEngine->head  = (uint16_t)((pEngine->head + bytes) % pEngine->ringBytes);
    pEngine->used += bytes;
    if (pEngine->used > pEngine->ringBytes)
    {
        pEngine->used     = pEngine->ringBytes;
        pEngine->bOverrun = true;
    }
}

/** @brief Counts what the hardware has put into the ring since the last time. */
static void
s_engineRxSync
(
    embrHalUartEngine_t *pEngine,
    bool                 bAll
)
{
    if (pEngine->rx.gate.mode != EMBR_HAL_ASYNC_RUNNING)
    {
        return;
    }
    bool bLost = false;
    s_engineRxCount(pEngine, pEngine->pPort->rxTake(pEngine, bAll, &bLost));
    pEngine->bOverrun = pEngine->bOverrun || bLost;
}

/** @brief Takes at most @p max of the oldest bytes; none if there are none. */
static uint16_t
s_engineRxCopy
(
    embrHalUartEngine_t *pEngine,
    uint8_t             *pOut,
    uint16_t             max
)
{
    for (;;)
    {
        s_engineRxSync(pEngine, true);
        const uint32_t used = pEngine->used;
        const uint16_t len  = used < max ? (uint16_t)used : max;
        if (len == 0U)
        {
            return 0U;
        }
        const uint32_t size = pEngine->ringBytes;
        uint32_t       at   = (pEngine->head + size - used) % size;
        for (uint16_t i = 0U; i < len; ++i)
        {
            pOut[i] = pEngine->pRing[at];
            at      = at + 1U < size ? at + 1U : 0U;
        }

        // A DMA goes on meanwhile. If it has run over the oldest bytes, these may be
        // a mix of old and new.
        const bool bBefore = pEngine->bOverrun;
        pEngine->bOverrun  = false;
        s_engineRxSync(pEngine, true);
        const bool bTorn  = pEngine->bOverrun;
        pEngine->bOverrun = bBefore || bTorn;
        if (!bTorn)
        {
            pEngine->used -= len;
            return len;
        }
    }
}
