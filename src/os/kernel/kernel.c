/**
 * @file kernel.c
 * @brief `kernel.h` and `time.h` on FreeRTOS and ESP-IDF.
 */

/* ==== Application Includes ================================================ */
#include "task_signal.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Forward Declarations ================================================ */

static embrOsStatus_t s_sleep(uint32_t ms);

/* ==== Function Implementations: The Kernel ================================ */

embrOsContext_t
embrOsContext
(
    void
)
{
    if (embrOsPortIsInInterrupt())
    {
        return EMBR_OS_CONTEXT_INTERRUPT;
    }
    return xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED
               ? EMBR_OS_CONTEXT_STARTUP
               : EMBR_OS_CONTEXT_TASK;
}

embrOsStatus_t
embrOsKernelRun
(
    void
)
{
    if (embrOsContext() == EMBR_OS_CONTEXT_INTERRUPT)
    {
        return EMBR_OS_CONTEXT;
    }
    if (embrOsContext() == EMBR_OS_CONTEXT_TASK)
    {
        return EMBR_OS_OK; // It runs already
    }
    embrOsPortRun();
    return EMBR_OS_NO_MEMORY; // The only reason for FreeRTOS to come back
}

/* ==== Function Implementations: Time ====================================== */

uint64_t
embrOsNowMs64
(
    void
)
{
    return embrOsPortNowMs();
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
    return s_sleep(ms);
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
    // The point is absolute, so being a tick late here doesn't add up.
    const uint64_t now  = embrOsPortNowMs();
    const uint64_t left = now < *pNextMs ? *pNextMs - now : 0U;
    return s_sleep(
        left < EMBR_OS_WAIT_FOREVER ? (uint32_t)left : EMBR_OS_WAIT_FOREVER - 1U
    );
}

/* ==== Static Function Implementations ===================================== */

/** @brief Waits, unless and until the task is asked to stop. */
static embrOsStatus_t
s_sleep
(
    uint32_t ms
)
{
    embrOsPortWait_t wait = embrOsPortWaitFor(ms);
    do
    {
        if ((embrOsPortSignals(0U) & EMBR_OS_SIGNAL_STOP) != 0U)
        {
            return EMBR_OS_DELETED;
        }
    } while (embrOsPortAwaitSignal(&wait));
    return EMBR_OS_OK;
}
