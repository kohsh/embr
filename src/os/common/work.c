/**
 * @file work.c
 * @brief `work.h`, on every kernel.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/time.h>
#include <embr/os/work.h>

/* ==== Constants =========================================================== */

#define STATE_IDLE    1U
#define STATE_READY   2U
#define STATE_DELAYED 3U

#define SIGNAL_NEW 1U /**< To the queue's task: look again. */

/* ==== Forward Declarations ================================================ */

static void     s_run(void *pArg);
static uint32_t s_takeDue(embrOsWorkQueue_t *pQueue);
static void     s_append(embrOsWorkQueue_t *pQueue, embrOsWork_t *pWork);
static void     s_unlink(embrOsWorkQueue_t *pQueue, embrOsWork_t *pWork);
static embrOsWaitList_t *s_cancellers(embrOsWorkQueue_t *pQueue);

/* ==== Function Implementations: The Queue ================================= */

embrOsStatus_t
embrOsWorkQueueStart
(
    embrOsWorkQueue_t        *pQueue,
    const embrOsTaskConfig_t *pCfg,
    void                     *pStack,
    size_t                    stackBytes
)
{
    if (pQueue == NULL || pCfg == NULL || pQueue->runs != 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pQueue->lock);
    pQueue->pReady            = NULL;
    pQueue->pDelayed          = NULL;
    pQueue->pRunning          = NULL;
    pQueue->cancellers.pFirst = NULL;
    embrOsTaskConfig_t config = *pCfg;
    config.entry              = s_run;
    config.pArg               = pQueue;
    pQueue->runs              = 1U; // The task may run before the call returns
    const embrOsStatus_t status =
        embrOsTaskStart(&pQueue->task, &config, pStack, stackBytes);
    pQueue->runs = status == EMBR_OS_OK ? 1U : 0U;
    return status;
}

embrOsStatus_t
embrOsWorkQueueStop
(
    embrOsWorkQueue_t *pQueue,
    uint32_t           timeoutMs
)
{
    if (pQueue == NULL || pQueue->runs == 0U)
    {
        return EMBR_OS_INVALID;
    }
    (void)embrOsTaskRequestStop(embrOsTaskRef(&pQueue->task));
    const embrOsStatus_t status = embrOsTaskJoin(&pQueue->task, timeoutMs);
    if (status != EMBR_OS_OK)
    {
        return status;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    while (pQueue->pReady != NULL)
    {
        s_unlink(pQueue, pQueue->pReady);
    }
    while (pQueue->pDelayed != NULL)
    {
        s_unlink(pQueue, pQueue->pDelayed);
    }
    pQueue->runs = 0U;
    embrOsSpinLockGive(&pQueue->lock, state);
    return EMBR_OS_OK;
}

/* ==== Function Implementations: Work ====================================== */

embrOsStatus_t
embrOsWorkInit
(
    embrOsWork_t      *pWork,
    embrOsWorkQueue_t *pQueue,
    embrOsWorkFn_t     fn,
    void              *pCtx
)
{
    if (pWork == NULL || pQueue == NULL || fn == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pWork = (embrOsWork_t){
        .pQueue = pQueue,
        .fn     = fn,
        .pCtx   = pCtx,
        .state  = STATE_IDLE,
    };
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsWorkSubmit
(
    embrOsWork_t *pWork
)
{
    return embrOsWorkSubmitIn(pWork, 0U);
}

embrOsStatus_t
embrOsWorkSubmitIn
(
    embrOsWork_t *pWork,
    uint32_t      delayMs
)
{
    // Only what doesn't change is looked at without the lock.
    if (pWork == NULL || pWork->fn == NULL || pWork->pQueue->runs == 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsWorkQueue_t *pQueue = pWork->pQueue;
    const uint64_t     atMs   = delayMs != 0U ? embrOsPortUntil(delayMs) : 0U;
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    if (pWork->cancelling != 0U)
    {
        embrOsSpinLockGive(&pQueue->lock, state);
        return EMBR_OS_DELETED;
    }
    if (delayMs != 0U || pWork->state != STATE_READY)
    {
        s_unlink(pQueue, pWork);
        pWork->atMs = atMs;
        if (delayMs == 0U)
        {
            s_append(pQueue, pWork);
        }
        else
        {
            embrOsWork_t **pp = &pQueue->pDelayed;
            while (*pp != NULL && (*pp)->atMs <= atMs)
            {
                pp = &(*pp)->pNext;
            }
            pWork->pNext = *pp;
            *pp          = pWork;
            pWork->state = STATE_DELAYED;
        }
    }
    embrOsSpinLockGive(&pQueue->lock, state);
    return embrOsTaskSignal(embrOsTaskRef(&pQueue->task), SIGNAL_NEW);
}

embrOsStatus_t
embrOsWorkCancel
(
    embrOsWork_t *pWork
)
{
    if (pWork == NULL || pWork->fn == NULL)
    {
        return EMBR_OS_INVALID;
    }
    embrOsWorkQueue_t *pQueue = pWork->pQueue;
    if (pQueue->runs == 0U)
    {
        return EMBR_OS_OK; // Its queue has stopped, or was never started
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    embrOsTaskRef_t self   = embrOsTaskSelf();
    embrOsWaiter_t  waiter = {
        .task     = self,
        .priority = embrOsTaskPriority(self),
    };
    embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    s_unlink(pQueue, pWork);
    if (pQueue->pRunning != pWork || self == embrOsTaskRef(&pQueue->task))
    {
        embrOsSpinLockGive(&pQueue->lock, state);
        return EMBR_OS_OK;
    }
    pWork->cancelling += 1U; // It may be about to submit itself again
    embrOsWaitListAdd(s_cancellers(pQueue), &waiter);
    const embrOsStatus_t status = embrOsWaitListAwait(
        s_cancellers(pQueue), &waiter, &pQueue->lock, state,
        EMBR_OS_WAIT_FOREVER
    );
    state              = embrOsSpinLockTake(&pQueue->lock);
    pWork->cancelling -= 1U;
    embrOsSpinLockGive(&pQueue->lock, state);
    return status;
}

/* ==== Static Function Implementations ===================================== */

/** @brief The queue's task. */
static void
s_run
(
    void *pArg
)
{
    embrOsWorkQueue_t *pQueue = (embrOsWorkQueue_t *)pArg;
    embrOsStatus_t     status = EMBR_OS_OK;
    while (status != EMBR_OS_DELETED && !embrOsTaskShouldStop())
    {
        const uint32_t waitMs = s_takeDue(pQueue);
        if (pQueue->pRunning == NULL)
        {
            status = embrOsTaskWaitSignal(SIGNAL_NEW, NULL, waitMs);
            continue;
        }
        embrOsWork_t *pWork = pQueue->pRunning; // Only this task changes it
        pWork->fn(pWork->pCtx);

        // From here on its memory may be gone, if somebody waits for that.
        embrOsWaitList_t       *pList  = s_cancellers(pQueue);
        bool                    bWoken = false;
        const embrOsSpinState_t state  = embrOsSpinLockTake(&pQueue->lock);
        pQueue->pRunning               = NULL;
        while (pList->pFirst != NULL)
        {
            bWoken = embrOsWaitListServe(pList, pList->pFirst) || bWoken;
        }
        embrOsSpinLockGive(&pQueue->lock, state);
        embrOsPortYield(bWoken);
    }
}

/** @brief Makes what is due the running one; else says how long until the next is. */
static uint32_t
s_takeDue
(
    embrOsWorkQueue_t *pQueue
)
{
    const uint64_t          now    = embrOsNowMs64();
    uint32_t                waitMs = EMBR_OS_WAIT_FOREVER;
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pQueue->lock);
    while (pQueue->pDelayed != NULL && pQueue->pDelayed->atMs <= now)
    {
        embrOsWork_t *pWork = pQueue->pDelayed;
        s_unlink(pQueue, pWork);
        s_append(pQueue, pWork);
    }
    embrOsWork_t *pWork = pQueue->pReady;
    if (pWork != NULL)
    {
        s_unlink(pQueue, pWork);
        pQueue->pRunning = pWork;
    }
    else if (pQueue->pDelayed != NULL)
    {
        const uint64_t left = pQueue->pDelayed->atMs - now;
        waitMs = left < EMBR_OS_WAIT_FOREVER ? (uint32_t)left
                                             : EMBR_OS_WAIT_FOREVER - 1U;
    }
    embrOsSpinLockGive(&pQueue->lock, state);
    return waitMs;
}

static void
s_append
(
    embrOsWorkQueue_t *pQueue,
    embrOsWork_t      *pWork
)
{
    embrOsWork_t **pp = &pQueue->pReady;
    while (*pp != NULL)
    {
        pp = &(*pp)->pNext;
    }
    pWork->pNext = NULL;
    pWork->state = STATE_READY;
    *pp          = pWork;
}

/** @brief Takes it off the list that it is on, if any. */
static void
s_unlink
(
    embrOsWorkQueue_t *pQueue,
    embrOsWork_t      *pWork
)
{
    if (pWork->state == STATE_IDLE)
    {
        return;
    }
    embrOsWork_t **pp =
        pWork->state == STATE_READY ? &pQueue->pReady : &pQueue->pDelayed;
    while (*pp != NULL && *pp != pWork)
    {
        pp = &(*pp)->pNext;
    }
    if (*pp != NULL)
    {
        *pp = pWork->pNext;
    }
    pWork->pNext = NULL;
    pWork->state = STATE_IDLE;
}

static embrOsWaitList_t *
s_cancellers
(
    embrOsWorkQueue_t *pQueue
)
{
    return (embrOsWaitList_t *)(void *)&pQueue->cancellers;
}
