/**
 * @file timer_queue.c
 * @brief Timers in the order they are due, on one hardware alarm.
 */

/* ==== Application Includes ================================================ */
#include "timer_queue.h"

#include "irq_slot.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static void s_insert(embrHalTimerQueue_t *pQueue, embrHalTimer_t *pTimer);
static void s_remove(embrHalTimerQueue_t *pQueue, embrHalTimer_t *pTimer);
static void s_scheduleNext(embrHalTimer_t *pTimer, uint64_t now);

/* ==== Function Implementations ============================================ */

void
embrHalTimerQueueStart
(
    embrHalTimerQueue_t *pQueue,
    embrHalTimer_t      *pTimer,
    uint32_t             delayUs,
    uint32_t             periodUs
)
{
    const embrHalTimerPort_t *pPort = pQueue->pPort;
    const uint32_t            state = pPort->irq.lock();
    s_remove(pQueue, pTimer);
    pTimer->dueUs    = pPort->nowUs() + delayUs;
    pTimer->periodUs = periodUs;
    s_insert(pQueue, pTimer);
    if (pQueue->pFirst == pTimer)
    {
        pPort->setAlarm(pTimer->dueUs);
    }
    pPort->irq.unlock(state);
}

void
embrHalTimerQueueStop
(
    embrHalTimerQueue_t *pQueue,
    embrHalTimer_t      *pTimer
)
{
    const embrHalIrqPort_t *pIrq  = &pQueue->pPort->irq;
    const uint32_t          state = pIrq->lock();
    s_remove(pQueue, pTimer); // The alarm may still come: then nothing is due
    pTimer->periodUs    = 0U;
    const bool bCurrent = pQueue->pCurrent == pTimer;
    pIrq->unlock(state);
    if (bCurrent)
    {
        embrHalIrqAwaitOtherCore(&pQueue->running, pIrq);
    }
}

uint64_t
embrHalTimerQueueNextUs
(
    const embrHalTimerQueue_t *pQueue
)
{
    if (pQueue->pFirst == NULL)
    {
        return UINT64_MAX;
    }
    const uint64_t now = pQueue->pPort->nowUs();
    const uint64_t due = pQueue->pFirst->dueUs;
    return due > now ? due - now : 0U;
}

void
embrHalTimerQueueRearm
(
    const embrHalTimerQueue_t *pQueue
)
{
    if (pQueue->pFirst != NULL)
    {
        pQueue->pPort->setAlarm(pQueue->pFirst->dueUs);
    }
}

void
embrHalTimerQueueRun
(
    embrHalTimerQueue_t *pQueue
)
{
    const embrHalTimerPort_t *pPort = pQueue->pPort;
    for (;;)
    {
        uint32_t        state  = pPort->irq.lock();
        const uint64_t  now    = pPort->nowUs();
        embrHalTimer_t *pTimer = pQueue->pFirst;
        if (pTimer == NULL || pTimer->dueUs > now)
        {
            if (pTimer != NULL)
            {
                pPort->setAlarm(pTimer->dueUs);
            }
            pPort->irq.unlock(state);
            return;
        }
        s_remove(pQueue, pTimer);
        if (pTimer->periodUs != 0U)
        {
            s_scheduleNext(pTimer, now);
            s_insert(pQueue, pTimer);
        }
        const embrHalTimerFn_t callback = pTimer->callback;
        void                  *pCtx     = pTimer->pCtx;
        pQueue->pCurrent                = pTimer;
        embrHalAtomicStoreU32Rel(&pQueue->running, pPort->irq.core() + 1U);
        pPort->irq.unlock(state);

        callback(pCtx); // Without the lock; it may start or stop any timer

        state            = pPort->irq.lock();
        pQueue->pCurrent = NULL;
        embrHalAtomicStoreU32Rel(&pQueue->running, 0U);
        pPort->irq.unlock(state);
    }
}

/* ==== Static Function Implementations ===================================== */

/** @brief Puts the timer behind those that are due before it or with it. */
static void
s_insert
(
    embrHalTimerQueue_t *pQueue,
    embrHalTimer_t      *pTimer
)
{
    embrHalTimer_t **ppAt = &pQueue->pFirst;
    while (*ppAt != NULL && (*ppAt)->dueUs <= pTimer->dueUs)
    {
        ppAt = &(*ppAt)->pNext;
    }
    pTimer->pNext   = *ppAt;
    *ppAt           = pTimer;
    pTimer->bQueued = true;
}

/** @brief Takes the timer out, if it is in. */
static void
s_remove
(
    embrHalTimerQueue_t *pQueue,
    embrHalTimer_t      *pTimer
)
{
    if (!pTimer->bQueued)
    {
        return;
    }
    embrHalTimer_t **ppAt = &pQueue->pFirst;
    while (*ppAt != pTimer)
    {
        ppAt = &(*ppAt)->pNext;
    }
    *ppAt           = pTimer->pNext;
    pTimer->pNext   = NULL;
    pTimer->bQueued = false;
}

/** @brief The next multiple of the period after @p now, so that times don't drift. */
static void
s_scheduleNext
(
    embrHalTimer_t *pTimer,
    uint64_t        now
)
{
    const uint64_t missed  = (now - pTimer->dueUs) / pTimer->periodUs;
    pTimer->dueUs         += (missed + 1U) * pTimer->periodUs;
}
