/**
 * @file wait.c
 * @brief `common/port.h` on Zephyr, and the signals of a thread.
 *
 * A `k_thread` has no room for them that is Embr's. A task's are in its embrOsTaskObj_t; any
 * other thread, such as the one of `main()`, takes one of a few places here when it first
 * waits or is signalled. All are in one list.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Static Variables ==================================================== */

static struct k_spinlock   s_lock; /**< For all below. */
static embrOsPortThread_t *s_pFirst = NULL;
#if CONFIG_EMBR_OS_OTHER_THREADS > 0
static embrOsPortThread_t s_others[CONFIG_EMBR_OS_OTHER_THREADS];
static size_t             s_otherCount = 0U;
#endif

/* ==== Forward Declarations ================================================ */

static void                s_add(embrOsPortThread_t *pMemory, k_tid_t thread);
static embrOsPortThread_t *s_find(k_tid_t thread);
static embrOsPortThread_t *s_findOrAdd(k_tid_t thread);

/* ==== Function Implementations: Signals =================================== */

void
embrOsPortAddThread
(
    embrOsPortThread_t *pMemory,
    k_tid_t             thread
)
{
    const k_spinlock_key_t key = k_spin_lock(&s_lock);
    s_add(pMemory, thread);
    k_spin_unlock(&s_lock, key);
}

void
embrOsPortRemoveThread
(
    embrOsPortThread_t *pMemory
)
{
    const k_spinlock_key_t key = k_spin_lock(&s_lock);
    embrOsPortThread_t   **pp  = &s_pFirst;
    while (*pp != NULL && *pp != pMemory)
    {
        pp = &(*pp)->pNext;
    }
    if (*pp != NULL)
    {
        *pp = pMemory->pNext;
    }
    k_spin_unlock(&s_lock, key);
}

bool
embrOsPortNotify
(
    k_tid_t  thread,
    uint32_t bits,
    bool    *pWaited
)
{
    *pWaited                       = false;
    const k_spinlock_key_t key     = k_spin_lock(&s_lock);
    embrOsPortThread_t    *pThread = s_findOrAdd(thread);
    if (pThread != NULL)
    {
        pThread->bits   |= bits;
        pThread->bWoken  = true;
        if (pThread->pWaits != NULL)
        {
            k_sem_give(pThread->pWaits); // Doesn't switch: interrupts are off
            *pWaited = true;
        }
    }
    k_spin_unlock(&s_lock, key);
    return pThread != NULL;
}

uint32_t
embrOsPortSignals
(
    uint32_t clear
)
{
    uint32_t               bits    = 0U;
    const k_spinlock_key_t key     = k_spin_lock(&s_lock);
    embrOsPortThread_t    *pThread = s_find(k_current_get());
    if (pThread != NULL)
    {
        bits           = pThread->bits;
        pThread->bits &= ~clear;
    }
    k_spin_unlock(&s_lock, key);
    return bits;
}

/* ==== Function Implementations: Waiting =================================== */

uint64_t
embrOsPortUntil
(
    uint32_t timeoutMs
)
{
    if (timeoutMs == EMBR_OS_WAIT_FOREVER)
    {
        return UINT64_MAX;
    }
    if (timeoutMs == EMBR_OS_NO_WAIT)
    {
        return embrOsNowMs64();
    }
    // In ticks, and only then in milliseconds, which may be shorter or longer. The tick that
    // runs already may be over in a moment.
    const uint64_t ticks =
        (uint64_t)k_uptime_ticks() + 1U + k_ms_to_ticks_ceil64(timeoutMs);
    return k_ticks_to_ms_ceil64(ticks);
}

bool
embrOsPortAwait
(
    uint64_t untilMs
)
{
    k_timeout_t timeout = K_FOREVER;
    if (untilMs != UINT64_MAX)
    {
        if (embrOsNowMs64() >= untilMs)
        {
            return false;
        }
        timeout = K_TIMEOUT_ABS_TICKS((k_ticks_t)k_ms_to_ticks_ceil64(untilMs));
    }
    struct k_sem woken;
    (void)k_sem_init(&woken, 0U, 1U);

    k_spinlock_key_t    key     = k_spin_lock(&s_lock);
    embrOsPortThread_t *pThread = s_findOrAdd(k_current_get());
    const bool          bNow    = pThread != NULL && pThread->bWoken;
    if (pThread != NULL)
    {
        pThread->pWaits = bNow ? NULL : &woken;
        pThread->bWoken = false;
    }
    k_spin_unlock(&s_lock, key);
    if (pThread == NULL)
    {
        (void)k_sleep(K_TICKS(1)); // Nobody can wake it, so it looks again
    }
    else if (!bNow)
    {
        (void)k_sem_take(&woken, timeout);
        key             = k_spin_lock(&s_lock);
        pThread->pWaits = NULL; // Nobody has it any more after this
        pThread->bWoken = false;
        k_spin_unlock(&s_lock, key);
    }
#ifdef CONFIG_OBJ_CORE_SEM
    k_obj_core_unlink(K_OBJ_CORE(&woken));
#endif
    return true;
}

bool
embrOsPortIsStopping
(
    void
)
{
    return (embrOsPortSignals(0U) & EMBR_OS_SIGNAL_STOP) != 0U;
}

bool
embrOsPortWake
(
    embrOsTaskRef_t task
)
{
    bool bWaited = false;
    // Without a place, it looks by itself.
    (void)embrOsPortNotify((k_tid_t)task, 0U, &bWaited);
    return bWaited;
}

void
embrOsPortYield
(
    bool bWoken
)
{
    // At the end of an interrupt, Zephyr looks by itself.
    if (bWoken && !k_is_in_isr())
    {
        k_reschedule();
    }
}

/* ==== Static Function Implementations: With The Lock Held ================= */

static void
s_add
(
    embrOsPortThread_t *pMemory,
    k_tid_t             thread
)
{
    *pMemory = (embrOsPortThread_t){.pNext = s_pFirst, .thread = thread};
    s_pFirst = pMemory;
}

/** @brief The thread's place; NULL if it has none. */
static embrOsPortThread_t *
s_find
(
    k_tid_t thread
)
{
    embrOsPortThread_t *pThread = s_pFirst;
    while (pThread != NULL && pThread->thread != thread)
    {
        pThread = pThread->pNext;
    }
    return pThread;
}

/** @brief The same, and gives it one if there is one left. */
static embrOsPortThread_t *
s_findOrAdd
(
    k_tid_t thread
)
{
    embrOsPortThread_t *pThread = s_find(thread);
#if CONFIG_EMBR_OS_OTHER_THREADS > 0
    if (pThread == NULL && s_otherCount < ARRAY_SIZE(s_others))
    {
        pThread = &s_others[s_otherCount++];
        s_add(pThread, thread);
    }
#endif
    return pThread;
}
