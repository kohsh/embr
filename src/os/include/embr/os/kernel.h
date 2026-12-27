/**
 * @file kernel.h
 * @brief Starting the kernel, and where the code that asks is running.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief Who is asking. @since os 2.0.0 */
typedef enum embrOsContextKind
{
    EMBR_OS_CONTEXT_STARTUP = 0, /**< The kernel doesn't run yet. */
    EMBR_OS_CONTEXT_TASK,        /**< A task: the only place that may wait. */
    EMBR_OS_CONTEXT_INTERRUPT,
} embrOsContext_t;

/**
 * @brief Hears of what can't go on. It may run in the middle of a task switch, with
 *        interrupts off: no kernel calls, and nothing that waits for an interrupt. The chip
 *        stops, or restarts on ESP-IDF, when it returns.
 * @param pReason What happened.
 * @param pTask   In which task; "" if in none.
 * @since os 2.0.0
 */
typedef void (*embrOsFatalFn_t)(
    void       *pCtx,
    const char *pReason,
    const char *pTask
);

/* ==== Public Function Declarations ======================================== */

/** @brief Where this runs. From anywhere. @since os 2.0.0 */
embrOsContext_t embrOsContext(void);

/**
 * @brief Runs the tasks that have been started. Not from a task or an interrupt.
 * @return Only if it couldn't, or on a kernel that already runs, such as ESP-IDF's.
 * @since os 2.0.0
 */
embrOsStatus_t embrOsKernelRun(void);

/**
 * @brief Names who hears of a stack overflow, and on FreeRTOS of a failed allocation. NULL is
 *        nobody. Before the kernel runs.
 * @since os 2.0.0
 */
void embrOsOnFatal(embrOsFatalFn_t handler, void *pCtx);

/** @brief Whether a call may wait here. From anywhere. @since os 2.0.0 */
static inline bool
embrOsCanWait(
    void
)
{
    return embrOsContext() == EMBR_OS_CONTEXT_TASK;
}

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
