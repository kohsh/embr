/**
 * @file event.h
 * @brief Flags that any number of tasks wait for, one or several at a time. The way to wait
 *        for more than one thing: each sets a flag of its own.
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

/* ==== Defines ============================================================= */

/** @brief Wait for one of the flags, and leave them set. @since os 2.0.0 */
#define EMBR_OS_EVENT_ANY (0U)
/** @brief Wait until all of the flags are set at once. @since os 2.0.0 */
#define EMBR_OS_EVENT_ALL (1U)
/** @brief Clear the flags that were waited for, once they have been seen. @since os 2.0.0 */
#define EMBR_OS_EVENT_CLEAR (2U)

/* ==== Types =============================================================== */

/** @brief 32 flags. Zeroed or static memory is one that isn't set up. @since os 2.0.0 */
typedef struct embrOsEvent
{
    embrOsSpinLock_t     lock;
    embrOsWaitListHead_t waiters;
    uint32_t             flags;
    uint32_t             ready; /**< 0 when it isn't set up. */
} embrOsEvent_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Sets it up, with all flags clear. Before anybody uses it. @since os 2.0.0 */
embrOsStatus_t embrOsEventInit(embrOsEvent_t *pEvent);

/**
 * @brief Sets @p flags. Each task that waited for them goes on, and sees all that were set;
 *        only then those that one of them clears are cleared. From anywhere.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsEventSet(embrOsEvent_t *pEvent, uint32_t flags);

/** @brief Clears @p flags. From anywhere. @since os 2.0.0 */
embrOsStatus_t embrOsEventClear(embrOsEvent_t *pEvent, uint32_t flags);

/** @brief The flags now. From anywhere. @since os 2.0.0 */
uint32_t embrOsEventGet(embrOsEvent_t *pEvent);

/**
 * @brief Waits for @p flags. From a task; with #EMBR_OS_NO_WAIT from anywhere.
 * @param pEvent    The flags.
 * @param flags     Which ones.
 * @param options   #EMBR_OS_EVENT_ANY or #EMBR_OS_EVENT_ALL, and #EMBR_OS_EVENT_CLEAR.
 * @param pSeen     All that were set then, before any was cleared; 0 unless #EMBR_OS_OK. May
 *                  be NULL.
 * @param timeoutMs The longest wait.
 * @return #EMBR_OS_TIMEOUT, or #EMBR_OS_DELETED if the task is asked to stop meanwhile.
 * @since os 2.0.0
 */
EMBR_OS_MUST_CHECK embrOsStatus_t embrOsEventWait(
    embrOsEvent_t *pEvent,
    uint32_t       flags,
    uint32_t       options,
    uint32_t      *pSeen,
    uint32_t       timeoutMs
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
