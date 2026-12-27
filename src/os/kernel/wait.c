/**
 * @file wait.c
 * @brief `common/port.h` on FreeRTOS and ESP-IDF: a wake-up is a notification without a value,
 *        in the slot of the signals.
 */

/* ==== Application Includes ================================================ */
#include "../common/port.h"

#include "task_signal.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/time.h>

/* ==== Constants =========================================================== */

/** @brief One tick, rounded up. */
#define TICK_MS ((1000U + configTICK_RATE_HZ - 1U) / configTICK_RATE_HZ)

/* ==== Function Implementations ============================================ */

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
    // The tick that runs already may be over in a moment.
    return embrOsPortNowMs() + timeoutMs + (timeoutMs != 0U ? TICK_MS : 0U);
}

bool
embrOsPortAwait
(
    uint64_t untilMs
)
{
    TickType_t ticks = portMAX_DELAY;
    if (untilMs != UINT64_MAX)
    {
        const uint64_t now = embrOsPortNowMs();
        if (now >= untilMs)
        {
            return false;
        }
        const uint64_t left = untilMs - now;
        ticks               = embrOsTicksUntil(
            0U, left < INT32_MAX ? (uint32_t)left : (uint32_t)INT32_MAX,
            configTICK_RATE_HZ
        );
    }
    (void)xTaskNotifyWaitIndexed(EMBR_OS_SIGNAL_SLOT, 0U, 0U, NULL, ticks);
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
    // The interrupt's variant also from a task: with a spin lock held, the other one would
    // turn the interrupts on again.
    BaseType_t woken = pdFALSE;
    (void)xTaskNotifyIndexedFromISR(
        (TaskHandle_t)task, EMBR_OS_SIGNAL_SLOT, 0U, eNoAction, &woken
    );
    return woken != pdFALSE;
}

void
embrOsPortYield
(
    bool bWoken
)
{
    if (!bWoken)
    {
        return;
    }
    if (embrOsPortIsInInterrupt())
    {
        embrOsPortSwitch(pdTRUE);
    }
    else if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        taskYIELD();
    }
}
