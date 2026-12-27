/**
 * @file common/port.h
 * @brief The little that `src/os/common/` needs from a kernel, beside embrOsSpinLockTake().
 *
 * To wait: look with the object's lock held, give the lock back, embrOsPortAwait(), look
 * again. A wake-up between the look and the wait isn't lost: the wait then ends at once. It
 * may also end for no reason.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Function Prototypes ================================================= */

/** @brief When a timeout from now is over, never too soon. UINT64_MAX is never. */
uint64_t embrOsPortUntil(uint32_t timeoutMs);

/**
 * @brief The task that asks waits until embrOsPortWake(), a signal, or @p untilMs.
 * @return False, without waiting, if @p untilMs is over.
 */
bool embrOsPortAwait(uint64_t untilMs);

/** @brief Whether the task that asks has been asked to stop. */
bool embrOsPortIsStopping(void);

/**
 * @brief Ends @p task's embrOsPortAwait(), or its next one. From anywhere, also with a spin
 *        lock held.
 * @return Whether embrOsPortYield() has something to do.
 */
bool embrOsPortWake(embrOsTaskRef_t task);

/** @brief Without a lock: lets the woken task run now if it is more important. */
void embrOsPortYield(bool bWoken);

#ifdef __cplusplus
}
#endif
