/**
 * @file wait_list.c
 * @brief The tasks that wait for an object.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Function Implementations ============================================ */

void
embrOsWaitListAdd
(
    embrOsWaitList_t *pList,
    embrOsWaiter_t   *pWaiter
)
{
    pWaiter->bServed    = false;
    embrOsWaiter_t **pp = &pList->pFirst;
    while (*pp != NULL && (*pp)->priority >= pWaiter->priority)
    {
        pp = &(*pp)->pNext;
    }
    pWaiter->pNext = *pp;
    *pp            = pWaiter;
}

void
embrOsWaitListRemove
(
    embrOsWaitList_t *pList,
    embrOsWaiter_t   *pWaiter
)
{
    for (embrOsWaiter_t **pp = &pList->pFirst; *pp != NULL; pp = &(*pp)->pNext)
    {
        if (*pp == pWaiter)
        {
            *pp = pWaiter->pNext;
            return;
        }
    }
}

bool
embrOsWaitListServe
(
    embrOsWaitList_t *pList,
    embrOsWaiter_t   *pWaiter
)
{
    embrOsWaitListRemove(pList, pWaiter);
    pWaiter->bServed = true;
    return embrOsPortWake(pWaiter->task);
}

embrOsStatus_t
embrOsWaitListAwait
(
    embrOsWaitList_t *pList,
    embrOsWaiter_t   *pWaiter,
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state,
    uint32_t          timeoutMs
)
{
    // Asked for without the lock: some kernels take one of their own for it.
    embrOsSpinLockGive(pLock, state);
    const uint64_t untilMs = embrOsPortUntil(timeoutMs);
    bool           bInTime = true;
    for (;;)
    {
        const bool bStop = embrOsPortIsStopping();
        state            = embrOsSpinLockTake(pLock);
        if (pWaiter->bServed || bStop || !bInTime)
        {
            break;
        }
        embrOsSpinLockGive(pLock, state);
        bInTime = embrOsPortAwait(untilMs);
    }
    const bool bServed = pWaiter->bServed;
    if (!bServed)
    {
        embrOsWaitListRemove(pList, pWaiter);
    }
    embrOsSpinLockGive(pLock, state);
    if (bServed)
    {
        return EMBR_OS_OK; // Also if it is to stop: what it was given would be lost
    }
    return embrOsPortIsStopping() ? EMBR_OS_DELETED : EMBR_OS_TIMEOUT;
}
