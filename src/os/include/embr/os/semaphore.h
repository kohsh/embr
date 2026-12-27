/**
 * @file semaphore.h
 * @brief A count that tasks wait for, and anybody raises.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>
#include <embr/os/wait.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief A semaphore. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsSemaphore
{
    embrOsSpinLock_t     lock;
    embrOsWaitListHead_t takers;
    uint32_t             count;
    uint32_t             most; /**< 0 when it isn't set up. */
} embrOsSemaphore_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sets a semaphore up. Before anybody uses it.
 * @param pSem  Its memory.
 * @param first What the count starts at.
 * @param most  The highest count; 1 for a semaphore that only says "something happened".
 * @since os 2.0.0
 */
embrOsStatus_t
embrOsSemaphoreInit(embrOsSemaphore_t *pSem, uint32_t first, uint32_t most);

/** @brief Raises the count, or lets the most important waiting task go on. From anywhere.
 *  @return #EMBR_OS_FULL if the count is at its highest, which for a count of 1 often doesn't
 *          matter. @since os 2.0.0 */
embrOsStatus_t embrOsSemaphoreGive(embrOsSemaphore_t *pSem);

/**
 * @brief Lowers the count, and waits until it can. From a task; with #EMBR_OS_NO_WAIT from
 *        anywhere.
 * @return #EMBR_OS_TIMEOUT if it wasn't raised in time; #EMBR_OS_DELETED if the task is asked
 *         to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t
embrOsSemaphoreTake(embrOsSemaphore_t *pSem, uint32_t timeoutMs);

/** @brief Sets the count to 0: what was given before doesn't count. From anywhere. @since os 2.0.0 */
void embrOsSemaphoreReset(embrOsSemaphore_t *pSem);

/** @brief The count now. From anywhere. @since os 2.0.0 */
uint32_t embrOsSemaphoreCount(embrOsSemaphore_t *pSem);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
