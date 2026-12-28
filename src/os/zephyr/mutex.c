/**
 * @file mutex.c
 * @brief `mutex.h`'s mutex on Zephyr: a `k_mutex`, which lends priorities by itself, but is
 *        always recursive.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>

/* ==== Internal Types ====================================================== */

typedef struct mutexStorage
{
    struct k_mutex       mutex;
    struct mutexStorage *pNextHeld; /**< Under s_lock. */
    uint32_t kind; /**< An embrOsMutexKind_t; 0 when it isn't set up. */
} mutexStorage_t;

_Static_assert(
    sizeof(mutexStorage_t) <= EMBR_OS_MUTEX_STORAGE_SIZE,
    "CONFIG_EMBR_OS_MUTEX_STORAGE_SIZE is too small"
);
_Static_assert(
    EMBR_OS_MUTEX_STORAGE_SIZE % 8U == 0U,
    "CONFIG_EMBR_OS_MUTEX_STORAGE_SIZE must be a multiple of 8"
);

/* ==== Static Variables ==================================================== */

/** @brief All that are locked now: Zephyr can't tell which ones a thread holds. */
static mutexStorage_t   *s_pFirstHeld = NULL;
static struct k_spinlock s_lock;

/* ==== Forward Declarations ================================================ */

static mutexStorage_t *s_storage(embrOsMutexObj_t *pMutex);
static void            s_addHeld(mutexStorage_t *pHw);
static void            s_removeHeld(mutexStorage_t *pHw);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsMutexInit
(
    embrOsMutexObj_t *pMutex,
    embrOsMutexKind_t kind
)
{
    if (pMutex == NULL ||
        (kind != EMBR_OS_MUTEX_PLAIN && kind != EMBR_OS_MUTEX_RECURSIVE))
    {
        return EMBR_OS_INVALID;
    }
    if (k_is_in_isr())
    {
        return EMBR_OS_CONTEXT;
    }
    mutexStorage_t *pHw = (mutexStorage_t *)(void *)pMutex->storage;
    (void)k_mutex_init(&pHw->mutex);
    pHw->kind = (uint32_t)kind;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexDeinit
(
    embrOsMutexObj_t *pMutex
)
{
    mutexStorage_t *pHw = s_storage(pMutex);
    if (pHw == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (k_is_in_isr())
    {
        return EMBR_OS_CONTEXT;
    }
    if (pHw->mutex.owner != NULL)
    {
        return EMBR_OS_INVALID;
    }
#ifdef CONFIG_OBJ_CORE_MUTEX
    k_obj_core_unlink(K_OBJ_CORE(&pHw->mutex));
#endif
    pHw->kind = 0U;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexLock
(
    embrOsMutexObj_t *pMutex,
    uint32_t          timeoutMs
)
{
    mutexStorage_t *pHw = s_storage(pMutex);
    if (pHw == NULL)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsContext_t context = embrOsContext();
    if (context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    // Only this thread can make this true or false, so it doesn't change meanwhile.
    if (pHw->kind == EMBR_OS_MUTEX_PLAIN && pHw->mutex.owner == k_current_get())
    {
        return EMBR_OS_INVALID;
    }
    if (k_mutex_lock(&pHw->mutex, embrOsPortTimeout(timeoutMs)) != 0)
    {
        return EMBR_OS_TIMEOUT;
    }
    if (pHw->mutex.lock_count == 1U)
    {
        s_addHeld(pHw);
    }
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexUnlock
(
    embrOsMutexObj_t *pMutex
)
{
    mutexStorage_t *pHw = s_storage(pMutex);
    if (pHw == NULL)
    {
        return EMBR_OS_INVALID;
    }
    const embrOsContext_t context = embrOsContext();
    if (context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    // Zephyr checks this too, but not in each configuration.
    if (pHw->mutex.owner != k_current_get())
    {
        return EMBR_OS_INVALID;
    }
    if (pHw->mutex.lock_count == 1U)
    {
        s_removeHeld(pHw); // From here on it may be somebody else's
    }
    return k_mutex_unlock(&pHw->mutex) == 0 ? EMBR_OS_OK : EMBR_OS_INVALID;
}

bool
embrOsPortHoldsMutex
(
    k_tid_t thread
)
{
    const k_spinlock_key_t key = k_spin_lock(&s_lock);
    const mutexStorage_t  *pHw = s_pFirstHeld;
    while (pHw != NULL && pHw->mutex.owner != thread)
    {
        pHw = pHw->pNextHeld;
    }
    k_spin_unlock(&s_lock, key);
    return pHw != NULL;
}

/* ==== Static Function Implementations ===================================== */

/** @brief What is in it; NULL if it isn't set up. */
static mutexStorage_t *
s_storage
(
    embrOsMutexObj_t *pMutex
)
{
    mutexStorage_t *pHw =
        pMutex == NULL ? NULL : (mutexStorage_t *)(void *)pMutex->storage;
    return pHw == NULL || pHw->kind == 0U ? NULL : pHw;
}

static void
s_addHeld
(
    mutexStorage_t *pHw
)
{
    const k_spinlock_key_t key = k_spin_lock(&s_lock);
    pHw->pNextHeld             = s_pFirstHeld;
    s_pFirstHeld               = pHw;
    k_spin_unlock(&s_lock, key);
}

static void
s_removeHeld
(
    mutexStorage_t *pHw
)
{
    const k_spinlock_key_t key = k_spin_lock(&s_lock);
    mutexStorage_t       **pp  = &s_pFirstHeld;
    while (*pp != NULL && *pp != pHw)
    {
        pp = &(*pp)->pNextHeld;
    }
    if (*pp != NULL)
    {
        *pp = pHw->pNextHeld;
    }
    k_spin_unlock(&s_lock, key);
}
