/**
 * @file timer.c
 * @brief `timer.h`, on every kernel: work that submits itself again.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/time.h>
#include <embr/os/timer.h>

/* ==== Forward Declarations ================================================ */

static void s_fire(void *pCtx);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsTimerInit
(
    embrOsTimer_t     *pTimer,
    embrOsWorkQueue_t *pQueue,
    embrOsWorkFn_t     fn,
    void              *pCtx
)
{
    if (pTimer == NULL || pQueue == NULL || fn == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pTimer = (embrOsTimer_t){.pQueue = pQueue, .fn = fn, .pCtx = pCtx};
    return embrOsWorkInit(&pTimer->work, pQueue, s_fire, pTimer);
}

embrOsStatus_t
embrOsTimerStart
(
    embrOsTimer_t *pTimer,
    uint32_t       delayMs,
    uint32_t       periodMs
)
{
    if (pTimer == NULL || pTimer->fn == NULL || pTimer->pQueue->runs == 0U)
    {
        return EMBR_OS_INVALID;
    }
    const uint64_t          now    = embrOsNowMs64();
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pTimer->pQueue->lock);
    pTimer->generation            += 1U;
    pTimer->dueMs                  = now + delayMs;
    pTimer->periodMs               = periodMs;
    embrOsSpinLockGive(&pTimer->pQueue->lock, state);
    return embrOsWorkSubmitIn(&pTimer->work, delayMs);
}

embrOsStatus_t
embrOsTimerStop
(
    embrOsTimer_t *pTimer
)
{
    if (pTimer == NULL || pTimer->fn == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (pTimer->pQueue->runs == 0U)
    {
        return EMBR_OS_OK; // Its queue has stopped, or was never started
    }
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pTimer->pQueue->lock);
    pTimer->generation            += 1U;
    embrOsSpinLockGive(&pTimer->pQueue->lock, state);
    return embrOsWorkCancel(&pTimer->work);
}

/* ==== Static Function Implementations ===================================== */

static void
s_fire
(
    void *pCtx
)
{
    embrOsTimer_t    *pTimer = (embrOsTimer_t *)pCtx;
    embrOsSpinLock_t *pLock  = &pTimer->pQueue->lock;
    embrOsSpinState_t state  = embrOsSpinLockTake(pLock);
    const uint32_t    before = pTimer->generation;
    embrOsSpinLockGive(pLock, state);

    pTimer->fn(pTimer->pCtx);

    // Whoever stops the timer waits for the end of this, so it is still there.
    const uint64_t now  = embrOsNowMs64();
    uint32_t       left = 0U;
    state               = embrOsSpinLockTake(pLock);
    const bool bGoesOn = pTimer->generation == before && pTimer->periodMs != 0U;
    if (bGoesOn)
    {
        pTimer->dueMs += pTimer->periodMs; // From when it was due, not from now
        left = pTimer->dueMs > now ? (uint32_t)(pTimer->dueMs - now) : 0U;
    }
    embrOsSpinLockGive(pLock, state);
    if (bGoesOn)
    {
        (void)embrOsWorkSubmitIn(&pTimer->work, left);
    }
}
