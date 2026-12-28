/**
 * @file kernel.c
 * @brief `kernel.h`, `time.h` and `mutex.h`'s spin lock on Zephyr.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

_Static_assert(
    sizeof(struct k_spinlock) <= sizeof(embrOsSpinLock_t),
    "a k_spinlock with these options doesn't fit in an embrOsSpinLock_t: turn "
    "off CONFIG_SPIN_VALIDATE or CONFIG_TICKET_SPINLOCKS"
);

/* ==== Forward Declarations ================================================ */

static embrOsStatus_t s_sleepUntil(uint64_t untilMs);

/* ==== Function Implementations: The Kernel ================================ */

embrOsContext_t
embrOsContext
(
    void
)
{
    if (k_is_in_isr())
    {
        return EMBR_OS_CONTEXT_INTERRUPT;
    }
    return k_is_pre_kernel() ? EMBR_OS_CONTEXT_STARTUP : EMBR_OS_CONTEXT_TASK;
}

embrOsStatus_t
embrOsKernelRun
(
    void
)
{
    // Zephyr has started it before main().
    return embrOsCanWait() ? EMBR_OS_OK : EMBR_OS_CONTEXT;
}

/* ==== Function Implementations: Time ====================================== */

uint64_t
embrOsNowMs64
(
    void
)
{
    return (uint64_t)k_uptime_get();
}

embrOsStatus_t
embrOsSleepMs
(
    uint32_t ms
)
{
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    return s_sleepUntil(embrOsPortUntil(ms));
}

embrOsStatus_t
embrOsSleepUntilNext
(
    uint64_t *pNextMs,
    uint32_t  periodMs
)
{
    if (pNextMs == NULL || periodMs == 0U)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    *pNextMs += periodMs;
    return s_sleepUntil(*pNextMs);
}

/* ==== Function Implementations: Spin Locks ================================ */

void
embrOsSpinLockInit
(
    embrOsSpinLock_t *pLock
)
{
    *pLock = (embrOsSpinLock_t){0};
}

embrOsSpinState_t
embrOsSpinLockTake
(
    embrOsSpinLock_t *pLock
)
{
    return (embrOsSpinState_t)k_spin_lock((struct k_spinlock *)(void *)pLock)
        .key;
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state
)
{
    const k_spinlock_key_t key = {.key = (int)state};
    k_spin_unlock((struct k_spinlock *)(void *)pLock, key);
}

/* ==== Static Function Implementations ===================================== */

/** @brief Waits, unless and until the task is asked to stop. */
static embrOsStatus_t
s_sleepUntil
(
    uint64_t untilMs
)
{
    do
    {
        if (embrOsPortIsStopping())
        {
            return EMBR_OS_DELETED;
        }
    } while (embrOsPortAwait(untilMs));
    return EMBR_OS_OK;
}
