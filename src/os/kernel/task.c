/**
 * @file task.c
 * @brief `task.h` on FreeRTOS and ESP-IDF.
 *
 * Signals are a task notification, in a slot of Embr's own. The highest bit is the request
 * to stop; it stays set.
 */

/* ==== Application Includes ================================================ */
#include "task_signal.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/task.h>
#include <embr/os/time.h>

/* ==== System Includes ===================================================== */
#if defined(ESP_PLATFORM)
#include <freertos/semphr.h>
#else
#include <semphr.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define MIN_STACK_BYTES 256U

/* ==== Internal Types ====================================================== */

typedef struct taskStorage
{
    StaticTask_t      tcb;
    StaticSemaphore_t endedMemory;
    SemaphoreHandle_t ended;
    TaskHandle_t      handle; /**< NULL when not started, and after the join. */
    embrOsTaskEntry_t entry;
    void             *pArg;
} taskStorage_t;

_Static_assert(
    sizeof(taskStorage_t) <= EMBR_OS_TASK_STORAGE_SIZE,
    "EMBR_OS_TASK_STORAGE_SIZE is too small"
);

/* ==== Forward Declarations ================================================ */

static void s_run(void *pArg);
static bool s_isAsleep(TaskHandle_t handle);

/* ==== Function Implementations: Start and End ============================= */

embrOsStatus_t
embrOsTaskStart
(
    embrOsTaskObj_t          *pTask,
    const embrOsTaskConfig_t *pCfg,
    void                     *pStack,
    size_t                    stackBytes
)
{
    if (pTask == NULL || pCfg == NULL || pCfg->entry == NULL ||
        pStack == NULL || pCfg->priority >= configMAX_PRIORITIES)
    {
        return EMBR_OS_INVALID;
    }
    if (stackBytes < MIN_STACK_BYTES)
    {
        return EMBR_OS_NO_MEMORY;
    }
    if (pCfg->core > configNUMBER_OF_CORES)
    {
        return EMBR_OS_UNSUPPORTED;
    }
    if (embrOsPortIsInInterrupt())
    {
        return EMBR_OS_CONTEXT;
    }
    taskStorage_t *pHw = (taskStorage_t *)(void *)pTask->storage;
    if (pHw->handle != NULL)
    {
        return EMBR_OS_INVALID;
    }
    pHw->entry            = pCfg->entry;
    pHw->pArg             = pCfg->pArg;
    const uint32_t before = embrOsPortBeforeCall();
    pHw->ended            = xSemaphoreCreateBinaryStatic(&pHw->endedMemory);
    // The task may run, and end, before the call that makes it has returned.
    const TaskHandle_t handle = embrOsPortCreateTask(
        s_run, pCfg->pName != NULL ? pCfg->pName : "", stackBytes, pHw,
        pCfg->priority, pStack, &pHw->tcb, pCfg->core
    );
    embrOsPortAfterCall(before);
    pHw->handle = handle;
    return handle != NULL ? EMBR_OS_OK : EMBR_OS_INVALID;
}

embrOsStatus_t
embrOsTaskJoin
(
    embrOsTaskObj_t *pTask,
    uint32_t         timeoutMs
)
{
    if (pTask == NULL)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    taskStorage_t *pHw = (taskStorage_t *)(void *)pTask->storage;
    if (pHw->handle == NULL || pHw->handle == xTaskGetCurrentTaskHandle())
    {
        return EMBR_OS_INVALID;
    }
    if (xSemaphoreTake(pHw->ended, embrOsPortTicks(timeoutMs)) != pdTRUE)
    {
        return EMBR_OS_TIMEOUT;
    }
    // It has said so, but may not be off its stack yet.
    while (!s_isAsleep(pHw->handle))
    {
        vTaskDelay(1U);
    }
    // A task that deletes itself is taken apart later, by the idle task. This one is gone
    // when the call returns.
    vTaskDelete(pHw->handle);
    vSemaphoreDelete(pHw->ended);
    pHw->handle = NULL;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskRequestStop
(
    embrOsTaskRef_t task
)
{
    if (task == NULL)
    {
        return EMBR_OS_INVALID;
    }
    embrOsPortNotify((TaskHandle_t)task, EMBR_OS_SIGNAL_STOP);
    return EMBR_OS_OK;
}

bool
embrOsTaskShouldStop
(
    void
)
{
    return embrOsCanWait() &&
           (embrOsPortSignals(0U) & EMBR_OS_SIGNAL_STOP) != 0U;
}

/* ==== Function Implementations: Who ======================================= */

embrOsTaskRef_t
embrOsTaskSelf
(
    void
)
{
    return embrOsCanWait() ? (embrOsTaskRef_t)xTaskGetCurrentTaskHandle()
                           : NULL;
}

embrOsTaskRef_t
embrOsTaskRef
(
    embrOsTaskObj_t *pTask
)
{
    return pTask == NULL
               ? NULL
               : (embrOsTaskRef_t)((taskStorage_t *)(void *)pTask->storage)
                     ->handle;
}

/* ==== Function Implementations: Signals =================================== */

embrOsStatus_t
embrOsTaskSignal
(
    embrOsTaskRef_t task,
    uint32_t        bits
)
{
    if (task == NULL || bits == 0U || (bits & ~EMBR_OS_SIGNALS_ALL) != 0U)
    {
        return EMBR_OS_INVALID;
    }
    embrOsPortNotify((TaskHandle_t)task, bits);
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskWaitSignal
(
    uint32_t  mask,
    uint32_t *pBits,
    uint32_t  timeoutMs
)
{
    if (pBits != NULL)
    {
        *pBits = 0U;
    }
    if (mask == 0U || (mask & ~EMBR_OS_SIGNALS_ALL) != 0U)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    embrOsPortWait_t wait = embrOsPortWaitFor(timeoutMs);
    for (;;)
    {
        const uint32_t set = embrOsPortSignals(0U);
        if ((set & EMBR_OS_SIGNAL_STOP) != 0U)
        {
            return EMBR_OS_DELETED;
        }
        if ((set & mask) != 0U)
        {
            // Only those seen: one that comes now stays for the next time.
            (void)embrOsPortSignals(set & mask);
            if (pBits != NULL)
            {
                *pBits = set & mask;
            }
            return EMBR_OS_OK;
        }
        if (!embrOsPortAwaitSignal(&wait))
        {
            return EMBR_OS_TIMEOUT;
        }
    }
}

/* ==== Function Implementations: Priority ================================== */

void
embrOsTaskYield
(
    void
)
{
    if (embrOsCanWait())
    {
        taskYIELD();
    }
}

embrOsStatus_t
embrOsTaskSetPriority
(
    embrOsTaskRef_t task,
    uint8_t         priority
)
{
    if (task == NULL || priority >= configMAX_PRIORITIES)
    {
        return EMBR_OS_INVALID;
    }
    if (embrOsPortIsInInterrupt())
    {
        return EMBR_OS_CONTEXT;
    }
    const uint32_t before = embrOsPortBeforeCall();
    vTaskPrioritySet((TaskHandle_t)task, priority);
    embrOsPortAfterCall(before);
    return EMBR_OS_OK;
}

uint8_t
embrOsTaskPriority
(
    embrOsTaskRef_t task
)
{
    if (task == NULL)
    {
        return 0U;
    }
    const uint32_t before   = embrOsPortBeforeCall();
    const uint8_t  priority = (uint8_t)uxTaskPriorityGet((TaskHandle_t)task);
    embrOsPortAfterCall(before);
    return priority;
}

/* ==== Static Function Implementations ===================================== */

static void
s_run
(
    void *pArg
)
{
    taskStorage_t *pHw = (taskStorage_t *)pArg;
    pHw->handle =
        xTaskGetCurrentTaskHandle(); // embrOsTaskStart() may not have yet
    pHw->entry(pHw->pArg);
    (void)xSemaphoreGive(pHw->ended);
    for (;;)
    {
        vTaskSuspend(NULL); // Until embrOsTaskJoin() deletes it
    }
}

/** @brief Whether a task that suspends itself has done so, and its core left its stack. */
static bool
s_isAsleep
(
    TaskHandle_t handle
)
{
    if (eTaskGetState(handle) != eSuspended)
    {
        return false;
    }
#if !defined(ESP_PLATFORM) && configNUMBER_OF_CORES > 1
    // FreeRTOS says so from the call on, while another core still runs it. Deleted now, it
    // would stay in the kernel's list of tasks to take apart, in memory that isn't its own
    // any more. ESP-IDF's kernel says that it runs.
    for (BaseType_t core = 0; core < (BaseType_t)configNUMBER_OF_CORES; ++core)
    {
        if (xTaskGetCurrentTaskHandleForCore(core) == handle)
        {
            return false;
        }
    }
#endif
    return true;
}
