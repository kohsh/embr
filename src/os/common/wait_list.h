/**
 * @file wait_list.h
 * @brief The tasks that wait for an object. All of it with the object's lock held, except
 *        embrOsWaitListAwait().
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/mutex.h>

/* ==== Type Definitions ==================================================== */

/** @brief One that waits, on its own stack. */
typedef struct embrOsWaiter
{
    struct embrOsWaiter *pNext;
    embrOsTaskRef_t      task;
    uint8_t              priority;
    bool  bServed; /**< Taken off the list by whoever gave it what it wants. */
    void *pData;   /**< What that is, is the object's business. */
    uint32_t want;
    uint32_t options;
} embrOsWaiter_t;

/** @brief They, the most important first, and of equal ones the first that came. */
typedef struct embrOsWaitList
{
    embrOsWaiter_t *pFirst;
} embrOsWaitList_t;

/* ==== Function Prototypes ================================================= */

/** @brief Puts the task that asks on the list. */
void embrOsWaitListAdd(embrOsWaitList_t *pList, embrOsWaiter_t *pWaiter);

/** @brief Takes @p pWaiter off, if it is on. */
void embrOsWaitListRemove(embrOsWaitList_t *pList, embrOsWaiter_t *pWaiter);

/**
 * @brief Says that @p pWaiter has what it wants, takes it off and wakes it. After this it may
 *        be gone at any moment that the lock isn't held.
 * @return embrOsPortWake()'s.
 */
bool embrOsWaitListServe(embrOsWaitList_t *pList, embrOsWaiter_t *pWaiter);

/**
 * @brief Gives the lock back and waits until somebody serves @p pWaiter, the time is over, or
 *        the task is asked to stop. @p pWaiter is off the list then.
 * @return #EMBR_OS_OK, #EMBR_OS_TIMEOUT or #EMBR_OS_DELETED. The lock isn't held.
 */
embrOsStatus_t embrOsWaitListAwait(
    embrOsWaitList_t *pList,
    embrOsWaiter_t   *pWaiter,
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state,
    uint32_t          timeoutMs
);
