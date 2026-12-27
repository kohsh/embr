/**
 * @file queue.c
 * @brief `queue.h`, on every kernel.
 *
 * Nobody waits to receive while there is an item, nor to send while there is room: whoever
 * brings one or the other serves the first in line at once.
 */

/* ==== Application Includes ================================================ */
#include "wait_list.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/queue.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define OPTION_FIRST 1U /**< A waiting sender's item goes to the front. */

/* ==== Forward Declarations ================================================ */

static embrOsStatus_t s_send(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          options,
    uint32_t          timeoutMs
);
static bool
s_put(embrOsQueueObj_t *pQueue, const void *pItem, uint32_t options);
static bool              s_serveSenders(embrOsQueueObj_t *pQueue);
static uint8_t          *s_slot(const embrOsQueueObj_t *pQueue, uint32_t index);
static embrOsWaitList_t *s_list(embrOsWaitListHead_t *pHead);
static bool              s_isReady(const embrOsQueueObj_t *pQueue);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsQueueInit
(
    embrOsQueueObj_t *pQueue,
    void             *pItems,
    size_t            itemSize,
    uint32_t          capacity
)
{
    if (pQueue == NULL || pItems == NULL || itemSize == 0U ||
        itemSize > UINT32_MAX || capacity == 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsSpinLockInit(&pQueue->lock);
    pQueue->senders.pFirst   = NULL;
    pQueue->receivers.pFirst = NULL;
    pQueue->pItems           = (uint8_t *)pItems;
    pQueue->itemSize         = (uint32_t)itemSize;
    pQueue->capacity         = capacity;
    pQueue->first            = 0U;
    pQueue->count            = 0U;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsQueueSend
(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
)
{
    return s_send(pQueue, pItem, 0U, timeoutMs);
}

embrOsStatus_t
embrOsQueueSendFirst
(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          timeoutMs
)
{
    return s_send(pQueue, pItem, OPTION_FIRST, timeoutMs);
}

embrOsStatus_t
embrOsQueueOverwrite
(
    embrOsQueueObj_t *pQueue,
    const void       *pItem
)
{
    if (!s_isReady(pQueue) || pItem == NULL || pQueue->capacity != 1U)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    pQueue->count                 = 0U;
    const bool bWoken             = s_put(pQueue, pItem, 0U);
    embrOsSpinLockGive(&pQueue->lock, state);
    embrOsPortYield(bWoken);
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsQueueReceive
(
    embrOsQueueObj_t *pQueue,
    void             *pItem,
    uint32_t          timeoutMs
)
{
    if (!s_isReady(pQueue) || pItem == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    embrOsTaskRef_t self   = embrOsTaskSelf();
    embrOsWaiter_t  waiter = {
        .task     = self,
        .priority = embrOsTaskPriority(self),
        .pData    = pItem,
    };
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    if (pQueue->count > 0U)
    {
        (void)memcpy(pItem, s_slot(pQueue, 0U), pQueue->itemSize);
        pQueue->first      = (pQueue->first + 1U) % pQueue->capacity;
        pQueue->count     -= 1U;
        const bool bWoken  = s_serveSenders(pQueue);
        embrOsSpinLockGive(&pQueue->lock, state);
        embrOsPortYield(bWoken);
        return EMBR_OS_OK;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pQueue->lock, state);
        return EMBR_OS_EMPTY;
    }
    embrOsWaitListAdd(s_list(&pQueue->receivers), &waiter);
    return embrOsWaitListAwait(
        s_list(&pQueue->receivers), &waiter, &pQueue->lock, state, timeoutMs
    );
}

embrOsStatus_t
embrOsQueuePeek
(
    embrOsQueueObj_t *pQueue,
    void             *pItem
)
{
    if (!s_isReady(pQueue) || pItem == NULL)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsSpinState_t state  = embrOsSpinLockTake(&pQueue->lock);
    const bool              bThere = pQueue->count > 0U;
    if (bThere)
    {
        (void)memcpy(pItem, s_slot(pQueue, 0U), pQueue->itemSize);
    }
    embrOsSpinLockGive(&pQueue->lock, state);
    return bThere ? EMBR_OS_OK : EMBR_OS_EMPTY;
}

uint32_t
embrOsQueueCount
(
    embrOsQueueObj_t *pQueue
)
{
    if (!s_isReady(pQueue))
    {
        return 0U;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    const uint32_t          count = pQueue->count;
    embrOsSpinLockGive(&pQueue->lock, state);
    return count;
}

uint32_t
embrOsQueueRoom
(
    embrOsQueueObj_t *pQueue
)
{
    return s_isReady(pQueue) ? pQueue->capacity - embrOsQueueCount(pQueue) : 0U;
}

embrOsStatus_t
embrOsQueueReset
(
    embrOsQueueObj_t *pQueue
)
{
    if (!s_isReady(pQueue))
    {
        return EMBR_OS_INVALID;
    }
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    pQueue->count                 = 0U;
    const bool bWoken             = s_serveSenders(pQueue);
    embrOsSpinLockGive(&pQueue->lock, state);
    embrOsPortYield(bWoken);
    return EMBR_OS_OK;
}

/* ==== Static Function Implementations ===================================== */

static embrOsStatus_t
s_send
(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          options,
    uint32_t          timeoutMs
)
{
    if (!s_isReady(pQueue) || pItem == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (timeoutMs != EMBR_OS_NO_WAIT && !embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    embrOsTaskRef_t self   = embrOsTaskSelf();
    embrOsWaiter_t  waiter = {
        .task     = self,
        .priority = embrOsTaskPriority(self),
        .pData    = (void *)(uintptr_t)pItem, // Only read
        .options  = options,
    };
    const embrOsSpinState_t state = embrOsSpinLockTake(&pQueue->lock);
    if (pQueue->count < pQueue->capacity)
    {
        const bool bWoken = s_put(pQueue, pItem, options);
        embrOsSpinLockGive(&pQueue->lock, state);
        embrOsPortYield(bWoken);
        return EMBR_OS_OK;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        embrOsSpinLockGive(&pQueue->lock, state);
        return EMBR_OS_FULL;
    }
    embrOsWaitListAdd(s_list(&pQueue->senders), &waiter);
    return embrOsWaitListAwait(
        s_list(&pQueue->senders), &waiter, &pQueue->lock, state, timeoutMs
    );
}

/** @brief Gives the item to the first that waits, or stores it: there is room. */
static bool
s_put
(
    embrOsQueueObj_t *pQueue,
    const void       *pItem,
    uint32_t          options
)
{
    embrOsWaitList_t *pReceivers = s_list(&pQueue->receivers);
    if (pReceivers->pFirst != NULL)
    {
        (void)memcpy(pReceivers->pFirst->pData, pItem, pQueue->itemSize);
        return embrOsWaitListServe(pReceivers, pReceivers->pFirst);
    }
    uint32_t index = pQueue->count;
    if ((options & OPTION_FIRST) != 0U)
    {
        pQueue->first =
            (pQueue->first + pQueue->capacity - 1U) % pQueue->capacity;
        index = 0U;
    }
    pQueue->count += 1U;
    (void)memcpy(s_slot(pQueue, index), pItem, pQueue->itemSize);
    return false;
}

/** @brief Stores what those that wait to send have, as far as there is room. */
static bool
s_serveSenders
(
    embrOsQueueObj_t *pQueue
)
{
    bool              bWoken   = false;
    embrOsWaitList_t *pSenders = s_list(&pQueue->senders);
    while (pSenders->pFirst != NULL && pQueue->count < pQueue->capacity)
    {
        embrOsWaiter_t *pSender = pSenders->pFirst;
        (void)s_put(pQueue, pSender->pData, pSender->options);
        bWoken = embrOsWaitListServe(pSenders, pSender) || bWoken;
    }
    return bWoken;
}

static uint8_t *
s_slot
(
    const embrOsQueueObj_t *pQueue,
    uint32_t                index
)
{
    const uint32_t slot = (pQueue->first + index) % pQueue->capacity;
    return &pQueue->pItems[(size_t)slot * pQueue->itemSize];
}

static embrOsWaitList_t *
s_list
(
    embrOsWaitListHead_t *pHead
)
{
    return (embrOsWaitList_t *)(void *)pHead;
}

static bool
s_isReady
(
    const embrOsQueueObj_t *pQueue
)
{
    return pQueue != NULL && pQueue->pItems != NULL;
}
