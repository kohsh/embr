/**
 * @file semaphore.c
 * @brief `semaphore.h`, on every kernel.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/semaphore.h>
#include <embr/os/time.h>

/* ==== Forward Declarations ================================================ */

static embrOsWaitList_t *s_takers(embrOsSemaphore_t *pSem);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsSemaphoreInit
(
    embrOsSemaphore_t *pSem,
    uint32_t           first,
    uint32_t           most
)
{
    if (pSem == NULL || most == 0U || first > most)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pSem->lock);
    pSem->takers.pFirst = NULL;
    pSem->count         = first;
    pSem->most          = most;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsSemaphoreGive
(
    embrOsSemaphore_t *pSem
)
{
    if (pSem == NULL || pSem->most == 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsStatus_t          status  = EMBR_OS_OK;
    bool                    bWoken  = false;
    embrOsWaitList_t       *pTakers = s_takers(pSem);
    const embrOsSpinState_t state   = embrOsSpinLockTake(&pSem->lock);
    if (pTakers->pFirst != NULL)
    {
        bWoken = embrOsWaitListServe(pTakers, pTakers->pFirst);
    }
    else if (pSem->count < pSem->most)
    {
        ++pSem->count;
    }
    else
    {
        status = EMBR_OS_FULL;
    }
    embrOsSpinLockGive(&pSem->lock, state);
    embrOsPortYield(bWoken);
    return status;
}

embrOsStatus_t
embrOsSemaphoreTake
(
    embrOsSemaphore_t *pSem,
    uint32_t           timeoutMs
)
{
    if (pSem == NULL || pSem->most == 0U)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    const embrOsTaskRef_t   self   = embrOsTaskSelf();
    embrOsWaiter_t          waiter = {.task     = self,
                                      .priority = embrOsTaskPriority(self)};
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pSem->lock);
    if (pSem->count > 0U)
    {
        --pSem->count;
        embrOsSpinLockGive(&pSem->lock, state);
        return EMBR_OS_OK;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pSem->lock, state);
        return EMBR_OS_TIMEOUT;
    }
    embrOsWaitListAdd(s_takers(pSem), &waiter);
    return embrOsWaitListAwait(
        s_takers(pSem), &waiter, &pSem->lock, state, timeoutMs
    );
}

void
embrOsSemaphoreReset
(
    embrOsSemaphore_t *pSem
)
{
    if (pSem != NULL && pSem->most != 0U)
    {
        const embrOsSpinState_t state = embrOsSpinLockTake(&pSem->lock);
        pSem->count                   = 0U; // Nobody waits while there is one
        embrOsSpinLockGive(&pSem->lock, state);
    }
}

uint32_t
embrOsSemaphoreCount
(
    embrOsSemaphore_t *pSem
)
{
    if (pSem == NULL || pSem->most == 0U)
    {
        return 0U;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pSem->lock);
    const uint32_t          count = pSem->count;
    embrOsSpinLockGive(&pSem->lock, state);
    return count;
}

/* ==== Static Function Implementations ===================================== */

static embrOsWaitList_t *
s_takers
(
    embrOsSemaphore_t *pSem
)
{
    return (embrOsWaitList_t *)(void *)&pSem->takers;
}
