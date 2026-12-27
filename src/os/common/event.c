/**
 * @file event.c
 * @brief `event.h`, on every kernel.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/event.h>
#include <embr/os/kernel.h>
#include <embr/os/time.h>

/* ==== Forward Declarations ================================================ */

static bool              s_isMet(uint32_t set, uint32_t want, uint32_t options);
static embrOsWaitList_t *s_waiters(embrOsEvent_t *pEvent);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsEventInit
(
    embrOsEvent_t *pEvent
)
{
    if (pEvent == NULL)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pEvent->lock);
    pEvent->waiters.pFirst = NULL;
    pEvent->flags          = 0U;
    pEvent->ready          = 1U;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsEventSet
(
    embrOsEvent_t *pEvent,
    uint32_t       flags
)
{
    if (pEvent == NULL || pEvent->ready == 0U)
    {
        return EMBR_OS_INVALID;
    }
    bool                    bWoken  = false;
    uint32_t                clear   = 0U;
    const embrOsSpinState_t state   = embrOsSpinLockTake(&pEvent->lock);
    pEvent->flags                  |= flags;
    embrOsWaiter_t *pNext           = NULL;
    for (embrOsWaiter_t *p = s_waiters(pEvent)->pFirst; p != NULL; p = pNext)
    {
        pNext = p->pNext; // It may be gone after this
        if (s_isMet(pEvent->flags, p->want, p->options))
        {
            clear |= (p->options & EMBR_OS_EVENT_CLEAR) != 0U ? p->want : 0U;
            *(uint32_t *)p->pData = pEvent->flags;
            bWoken = embrOsWaitListServe(s_waiters(pEvent), p) || bWoken;
        }
    }
    pEvent->flags &= ~clear;
    embrOsSpinLockGive(&pEvent->lock, state);
    embrOsPortYield(bWoken);
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsEventClear
(
    embrOsEvent_t *pEvent,
    uint32_t       flags
)
{
    if (pEvent == NULL || pEvent->ready == 0U)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pEvent->lock);
    pEvent->flags                 &= ~flags;
    embrOsSpinLockGive(&pEvent->lock, state);
    return EMBR_OS_OK;
}

uint32_t
embrOsEventGet
(
    embrOsEvent_t *pEvent
)
{
    if (pEvent == NULL || pEvent->ready == 0U)
    {
        return 0U;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pEvent->lock);
    const uint32_t          flags = pEvent->flags;
    embrOsSpinLockGive(&pEvent->lock, state);
    return flags;
}

embrOsStatus_t
embrOsEventWait
(
    embrOsEvent_t *pEvent,
    uint32_t       flags,
    uint32_t       options,
    uint32_t      *pSeen,
    uint32_t       timeoutMs
)
{
    if (pSeen != NULL)
    {
        *pSeen = 0U;
    }
    if (pEvent == NULL || pEvent->ready == 0U || flags == 0U)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    uint32_t              seen   = 0U;
    const embrOsTaskRef_t self   = embrOsTaskSelf();
    embrOsWaiter_t        waiter = {
        .task     = self,
        .priority = embrOsTaskPriority(self),
        .pData    = &seen,
        .want     = flags,
        .options  = options,
    };
    embrOsStatus_t          status = EMBR_OS_OK;
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pEvent->lock);
    if (s_isMet(pEvent->flags, flags, options))
    {
        seen = pEvent->flags;
        pEvent->flags &=
            (options & EMBR_OS_EVENT_CLEAR) != 0U ? ~flags : UINT32_MAX;
        embrOsSpinLockGive(&pEvent->lock, state);
    }
    else if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pEvent->lock, state);
        status = EMBR_OS_TIMEOUT;
    }
    else
    {
        embrOsWaitListAdd(s_waiters(pEvent), &waiter);
        status = embrOsWaitListAwait(
            s_waiters(pEvent), &waiter, &pEvent->lock, state, timeoutMs
        );
    }
    if (pSeen != NULL)
    {
        *pSeen = seen;
    }
    return status;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isMet
(
    uint32_t set,
    uint32_t want,
    uint32_t options
)
{
    return (options & EMBR_OS_EVENT_ALL) != 0U ? (set & want) == want
                                               : (set & want) != 0U;
}

static embrOsWaitList_t *
s_waiters
(
    embrOsEvent_t *pEvent
)
{
    return (embrOsWaitList_t *)(void *)&pEvent->waiters;
}
