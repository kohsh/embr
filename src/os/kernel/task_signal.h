/**
 * @file task_signal.h
 * @brief A task's signals, for the calls that a request to stop ends: a notification slot.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Constants =========================================================== */

/** @brief The slot. 0 is the application's, and the stream buffers'. */
#define EMBR_OS_SIGNAL_SLOT 1U
/** @brief The request to stop. */
#define EMBR_OS_SIGNAL_STOP (1UL << 31U)

#if configTASK_NOTIFICATION_ARRAY_ENTRIES < 2
#error                                                                         \
    "embr::os needs configTASK_NOTIFICATION_ARRAY_ENTRIES (CONFIG_FREERTOS_TASK_NOTIFICATION_ARRAY_ENTRIES) of 2 or more"
#endif

/* ==== Type Definitions ==================================================== */

/** @brief What is left of a timeout, over several waits. */
typedef struct embrOsPortWait
{
    TimeOut_t  start;
    TickType_t left;
} embrOsPortWait_t;

/* ==== Inline Functions ==================================================== */

/** @brief Starts a timeout. */
static inline embrOsPortWait_t
embrOsPortWaitFor(
    uint32_t timeoutMs
)
{
    embrOsPortWait_t wait = {.left = embrOsPortTicks(timeoutMs)};
    vTaskSetTimeOutState(&wait.start);
    return wait;
}

/** @brief Sets @p bits in @p task and wakes it. From anywhere. */
static inline void
embrOsPortNotify(
    TaskHandle_t task,
    uint32_t     bits
)
{
    if (embrOsPortIsInInterrupt())
    {
        BaseType_t woken = pdFALSE;
        (void)xTaskNotifyIndexedFromISR(
            task, EMBR_OS_SIGNAL_SLOT, bits, eSetBits, &woken
        );
        embrOsPortSwitch(woken);
        return;
    }
    const uint32_t before = embrOsPortBeforeCall();
    (void)xTaskNotifyIndexed(task, EMBR_OS_SIGNAL_SLOT, bits, eSetBits);
    embrOsPortAfterCall(before);
}

/** @brief The signals of the task that asks, before @p clear is cleared in them. */
static inline uint32_t
embrOsPortSignals(
    uint32_t clear
)
{
    return ulTaskNotifyValueClearIndexed(NULL, EMBR_OS_SIGNAL_SLOT, clear);
}

/**
 * @brief Waits for any signal, also one that came since the last wait. Look at
 *        embrOsPortSignals() before and after.
 * @return False if the time is over.
 */
static inline bool
embrOsPortAwaitSignal(
    embrOsPortWait_t *pWait
)
{
    if (xTaskCheckForTimeOut(&pWait->start, &pWait->left) != pdFALSE)
    {
        return false;
    }
    // Nothing is cleared here, so it doesn't matter why it returns.
    (void)xTaskNotifyWaitIndexed(
        EMBR_OS_SIGNAL_SLOT, 0U, 0U, NULL, pWait->left
    );
    return true;
}
