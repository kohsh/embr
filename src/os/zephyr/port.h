/**
 * @file zephyr/port.h
 * @brief What the parts of the Zephyr backend share: a thread's signals, and priorities.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "../common/port.h"

/* ==== System Includes ===================================================== */
#include <zephyr/kernel.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief The signal that is a request to stop. It stays set. */
#define EMBR_OS_SIGNAL_STOP (1UL << 31U)

/** @brief The highest priority of a task: Zephyr's 0. */
#define EMBR_OS_PRIORITY_MOST ((uint32_t)K_LOWEST_APPLICATION_THREAD_PRIO)

/* ==== Type Definitions ==================================================== */

/** @brief What a thread needs to be signalled and woken. All of it is wait.c's. */
typedef struct embrOsPortThread
{
    struct embrOsPortThread *pNext;
    k_tid_t                  thread;
    uint32_t                 bits;
    struct k_sem            *pWaits; /**< On its stack, while it waits. */
    bool                     bWoken; /**< Since its last wait. */
} embrOsPortThread_t;

/* ==== Function Prototypes ================================================= */

/** @brief From now on, @p thread has its signals in @p pMemory, all clear. */
void embrOsPortAddThread(embrOsPortThread_t *pMemory, k_tid_t thread);

/** @brief Gives @p pMemory back. */
void embrOsPortRemoveThread(embrOsPortThread_t *pMemory);

/**
 * @brief Sets signals in a thread, and ends its embrOsPortAwait(), or its next one. From
 *        anywhere.
 * @param thread  Whom.
 * @param bits    Which ones; 0 only wakes it.
 * @param pWaited Whether it was waiting.
 * @return False if there is no more memory for a thread that isn't Embr's.
 */
bool embrOsPortNotify(k_tid_t thread, uint32_t bits, bool *pWaited);

/** @brief The signals of the thread that asks, before @p clear is cleared in them. */
uint32_t embrOsPortSignals(uint32_t clear);

/**
 * @brief Whether @p thread holds one of Embr's mutexes. Of another thread's, one that changes
 *        hands at this moment may be missed.
 */
bool embrOsPortHoldsMutex(k_tid_t thread);

/* ==== Inline Functions ==================================================== */

/** @brief Zephyr's priority for one of Embr's, where a higher number is more important. */
static inline int
embrOsPortToKernel(
    uint8_t priority
)
{
    return K_LOWEST_APPLICATION_THREAD_PRIO - (int)priority;
}

/** @brief The opposite. A cooperative thread is above all tasks, the idle thread at 0. */
static inline uint8_t
embrOsPortFromKernel(
    int priority
)
{
    return priority > K_LOWEST_APPLICATION_THREAD_PRIO
               ? 0U
               : (uint8_t)(K_LOWEST_APPLICATION_THREAD_PRIO - priority);
}

/** @brief A timeout, never too short: Zephyr adds the tick that runs already. */
static inline k_timeout_t
embrOsPortTimeout(
    uint32_t ms
)
{
    return ms == UINT32_MAX ? K_FOREVER
                            : K_TICKS((k_ticks_t)k_ms_to_ticks_ceil64(ms));
}
