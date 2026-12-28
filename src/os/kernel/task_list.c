/**
 * @file task_list.c
 * @brief embrOsTaskList() on FreeRTOS and ESP-IDF.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>
#include <embr/os/kernel.h>

/* ==== System Includes ===================================================== */
#if defined(ESP_PLATFORM)
#include <esp_ipc.h>
#endif

/* ==== Standard Library Includes =========================================== */
#include <string.h>

#if configUSE_TRACE_FACILITY == 1

_Static_assert(
    sizeof(TaskStatus_t) <= sizeof(embrOsTaskWork_t),
    "embrOsTaskWork_t is too small"
);

/* ==== Forward Declarations ================================================ */

static uint32_t s_permille(
    const TaskStatus_t         *pNow,
    configRUN_TIME_COUNTER_TYPE now,
    const embrOsTaskInfo_t     *pLast,
    size_t                      lastCount
);
static embrOsTaskState_t s_state(const TaskStatus_t *pTask);
static void              s_addUp(void);
#if defined(ESP_PLATFORM) && configGENERATE_RUN_TIME_STATS == 1 &&             \
    configNUMBER_OF_CORES > 1
static void s_nothing(void *pArg);
#endif

#endif

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsTaskList
(
    embrOsTaskInfo_t *pTasks,
    embrOsTaskWork_t *pWork,
    size_t            capacity,
    size_t           *pCount
)
{
    if (pTasks == NULL || pWork == NULL || pCount == NULL || *pCount > capacity)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    const size_t lastCount = *pCount;
    *pCount                = 0U;
#if configUSE_TRACE_FACILITY == 1
    // The kernel wants an array of its own type. It fits, as each piece of work does.
    TaskStatus_t *pFound = (TaskStatus_t *)(void *)pWork;
    s_addUp();
    configRUN_TIME_COUNTER_TYPE now = 0U;
    // No task may go, and take its name with it, before that is copied.
    vTaskSuspendAll();
    const size_t count =
        (size_t)uxTaskGetSystemState(pFound, (UBaseType_t)capacity, &now);
    // All shares first: they need the array as the last call has left it.
    for (size_t i = 0U; i < count; ++i)
    {
        pFound[i].xTaskNumber =
            (UBaseType_t)s_permille(&pFound[i], now, pTasks, lastCount);
    }
    for (size_t i = 0U; i < count; ++i)
    {
        embrOsTaskInfo_t *pInfo = &pTasks[i];
        *pInfo                  = (embrOsTaskInfo_t){
            .task           = (embrOsTaskRef_t)pFound[i].xHandle,
            .state          = s_state(&pFound[i]),
            .priority       = (uint8_t)pFound[i].uxCurrentPriority,
            .cpuPermille    = (uint16_t)pFound[i].xTaskNumber,
            .stackLeftBytes = (uint32_t)pFound[i].usStackHighWaterMark *
                              (uint32_t)sizeof(StackType_t),
            .ran            = pFound[i].ulRunTimeCounter,
            .asked          = now,
        };
        (void)strncpy(
            pInfo->name, pFound[i].pcTaskName, sizeof pInfo->name - 1U
        );
    }
    (void)xTaskResumeAll();
    *pCount = count;
    return count > 0U ? EMBR_OS_OK : EMBR_OS_NO_MEMORY;
#else
    (void)lastCount;
    return EMBR_OS_UNSUPPORTED;
#endif
}

#if configUSE_TRACE_FACILITY == 1

/* ==== Static Function Implementations ===================================== */

/** @brief embrOsTaskInfo_t::cpuPermille of @p pNow, since it was in @p pLast. */
static uint32_t
s_permille
(
    const TaskStatus_t         *pNow,
    configRUN_TIME_COUNTER_TYPE now,
    const embrOsTaskInfo_t     *pLast,
    size_t                      lastCount
)
{
#if configGENERATE_RUN_TIME_STATS == 1
    // In the counter's own type, which may have started over.
    configRUN_TIME_COUNTER_TYPE ran    = pNow->ulRunTimeCounter;
    configRUN_TIME_COUNTER_TYPE passed = now;
    for (size_t i = 0U; i < lastCount; ++i)
    {
        if (pLast[i].task == (embrOsTaskRef_t)pNow->xHandle)
        {
            passed = now - (configRUN_TIME_COUNTER_TYPE)pLast[i].asked;
            ran    = ran - (configRUN_TIME_COUNTER_TYPE)pLast[i].ran;
            if (ran > passed)
            {
                ran =
                    pNow->ulRunTimeCounter; // A new task in the old one's memory
            }
            break;
        }
    }
    if (passed == 0U)
    {
        return 0U;
    }
    const uint64_t permille = ((uint64_t)ran * 1000U) / passed;
    return permille < 1000U ? (uint32_t)permille : 1000U;
#else
    (void)pNow;
    (void)now;
    (void)pLast;
    (void)lastCount;
    return EMBR_OS_CPU_UNKNOWN;
#endif
}

/**
 * @brief Has each core switch. The kernel only adds up then what a task has run, and a task
 *        that nothing interrupts may not have been switched for long.
 */
static void
s_addUp
(
    void
)
{
#if defined(ESP_PLATFORM) && configGENERATE_RUN_TIME_STATS == 1 &&             \
    configNUMBER_OF_CORES > 1
    for (uint32_t core = 0U; core < (uint32_t)configNUMBER_OF_CORES; ++core)
    {
        // Runs in a task of the highest priority there.
        (void)esp_ipc_call_blocking(core, s_nothing, NULL);
    }
#elif configGENERATE_RUN_TIME_STATS == 1 && configNUMBER_OF_CORES > 1
    for (BaseType_t core = 0; core < (BaseType_t)configNUMBER_OF_CORES; ++core)
    {
        if (core != (BaseType_t)portGET_CORE_ID())
        {
            portYIELD_CORE(core);
        }
    }
    // The other one does it at its next interrupt, some instructions from now.
    const configRUN_TIME_COUNTER_TYPE asked = portGET_RUN_TIME_COUNTER_VALUE();
    while ((configRUN_TIME_COUNTER_TYPE)(portGET_RUN_TIME_COUNTER_VALUE() -
                                         asked) < 20U)
    {
    }
#endif
    taskYIELD();
}

#if defined(ESP_PLATFORM) && configGENERATE_RUN_TIME_STATS == 1 &&             \
    configNUMBER_OF_CORES > 1
static void
s_nothing
(
    void *pArg
)
{
    (void)pArg;
}
#endif

static embrOsTaskState_t
s_state
(
    const TaskStatus_t *pTask
)
{
#if defined(ESP_PLATFORM)
    // Its list takes a wait without an end for a suspended task, and one that runs on the
    // other core for one that is ready.
    const eTaskState state = eTaskGetState(pTask->xHandle);
#else
    const eTaskState state = pTask->eCurrentState;
#endif
    switch (state)
    {
        case eRunning: return EMBR_OS_TASK_RUNNING;
        case eReady: return EMBR_OS_TASK_READY;
        case eBlocked: return EMBR_OS_TASK_WAITING;
        case eSuspended:
        case eDeleted:
        case eInvalid:
        default: return EMBR_OS_TASK_ENDED;
    }
}

#endif
