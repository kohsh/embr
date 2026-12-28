/**
 * @file task_list.c
 * @brief embrOsTaskList() on Zephyr.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>
#include <embr/os/kernel.h>

/* ==== System Includes ===================================================== */
#include <zephyr/kernel_structs.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

#ifdef CONFIG_THREAD_MONITOR

/* ==== Internal Types ====================================================== */

/** @brief One thread, until all are known. */
typedef struct found
{
    embrOsTaskRef_t   task;
    uint64_t          ran;
    embrOsTaskState_t state;
    uint32_t          stackLeftBytes;
    char              name[EMBR_OS_TASK_NAME_SIZE];
    uint16_t          cpuPermille;
    uint8_t           priority;
} found_t;

_Static_assert(
    sizeof(found_t) <= sizeof(embrOsTaskWork_t),
    "embrOsTaskWork_t is too small"
);

/** @brief Where s_find() puts them. */
typedef struct search
{
    embrOsTaskWork_t *pWork;
    size_t            capacity;
    size_t            count; /**< Also of those that there is no room for. */
} search_t;

/* ==== Forward Declarations ================================================ */

static void              s_find(const struct k_thread *pThread, void *pSearch);
static embrOsTaskState_t s_state(const struct k_thread *pThread);
static uint64_t          s_ran(const struct k_thread *pThread);
static uint64_t          s_now(void);
static uint16_t          s_permille(
    const found_t          *pFound,
    uint64_t                now,
    const embrOsTaskInfo_t *pLast,
    size_t                  lastCount
);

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
#ifdef CONFIG_THREAD_MONITOR
    search_t search = {.pWork = pWork, .capacity = capacity};
#ifdef CONFIG_SMP
    k_thread_foreach(s_find, &search);
    const uint64_t now = s_now();
#else
    // No thread can go meanwhile, and interrupts stay on.
    k_sched_lock();
    k_thread_foreach_unlocked(s_find, &search);
    const uint64_t now = s_now();
    k_sched_unlock();
#endif
    if (search.count > capacity)
    {
        return EMBR_OS_NO_MEMORY;
    }
    // All shares first: they need the array as the last call has left it.
    for (size_t i = 0U; i < search.count; ++i)
    {
        found_t *pFound     = (found_t *)(void *)pWork[i].storage;
        pFound->cpuPermille = s_permille(pFound, now, pTasks, lastCount);
    }
    for (size_t i = 0U; i < search.count; ++i)
    {
        const found_t *pFound = (const found_t *)(const void *)pWork[i].storage;
        pTasks[i]             = (embrOsTaskInfo_t){
            .task           = pFound->task,
            .state          = pFound->state,
            .priority       = pFound->priority,
            .cpuPermille    = pFound->cpuPermille,
            .stackLeftBytes = pFound->stackLeftBytes,
            .ran            = pFound->ran,
            .asked          = now,
        };
        (void)memcpy(pTasks[i].name, pFound->name, sizeof pTasks[i].name);
    }
    *pCount = search.count;
    return EMBR_OS_OK;
#else
    (void)lastCount;
    return EMBR_OS_UNSUPPORTED;
#endif
}

#ifdef CONFIG_THREAD_MONITOR

/* ==== Static Function Implementations ===================================== */

static void
s_find
(
    const struct k_thread *pThread,
    void                  *pSearch
)
{
    search_t    *pTo   = (search_t *)pSearch;
    const size_t index = pTo->count++;
    if (index >= pTo->capacity)
    {
        return;
    }
    k_tid_t  thread = (k_tid_t)pThread;
    found_t *pFound = (found_t *)(void *)pTo->pWork[index].storage;
    *pFound         = (found_t){
        .task     = (embrOsTaskRef_t)thread,
        .ran      = s_ran(pThread),
        .state    = s_state(pThread),
        .priority = embrOsPortFromKernel(k_thread_priority_get(thread)),
    };
    if (embrOsTaskStackLeft(pFound->task, &pFound->stackLeftBytes) !=
        EMBR_OS_OK)
    {
        pFound->stackLeftBytes = EMBR_OS_STACK_UNKNOWN;
    }
    const char *pName = k_thread_name_get(thread);
    if (pName != NULL)
    {
        (void)strncpy(pFound->name, pName, sizeof pFound->name - 1U);
    }
}

static embrOsTaskState_t
s_state
(
    const struct k_thread *pThread
)
{
    for (unsigned int cpu = 0U; cpu < arch_num_cpus(); ++cpu)
    {
        if (_kernel.cpus[cpu].current == pThread)
        {
            return EMBR_OS_TASK_RUNNING;
        }
    }
    const uint32_t state = pThread->base.thread_state;
    if ((state & (_THREAD_DEAD | _THREAD_SUSPENDED)) != 0U)
    {
        return EMBR_OS_TASK_ENDED;
    }
    return (state & (_THREAD_PENDING | _THREAD_SLEEPING)) != 0U
               ? EMBR_OS_TASK_WAITING
               : EMBR_OS_TASK_READY;
}

/** @brief The cycles that it has had. */
static uint64_t
s_ran
(
    const struct k_thread *pThread
)
{
#ifdef CONFIG_SCHED_THREAD_USAGE_ALL
    k_thread_runtime_stats_t stats;
    if (k_thread_runtime_stats_get((k_tid_t)pThread, &stats) == 0)
    {
        return stats.execution_cycles;
    }
#else
    (void)pThread;
#endif
    return 0U;
}

/** @brief The cycles of one core so far, on the same clock; 0 if nobody counts them. */
static uint64_t
s_now
(
    void
)
{
#ifdef CONFIG_SCHED_THREAD_USAGE_ALL
    k_thread_runtime_stats_t stats;
    if (k_thread_runtime_stats_all_get(&stats) == 0)
    {
        return stats.execution_cycles / arch_num_cpus();
    }
#endif
    return 0U;
}

/** @brief embrOsTaskInfo_t::cpuPermille of @p pFound, since it was in @p pLast. */
static uint16_t
s_permille
(
    const found_t          *pFound,
    uint64_t                now,
    const embrOsTaskInfo_t *pLast,
    size_t                  lastCount
)
{
    if (!IS_ENABLED(CONFIG_SCHED_THREAD_USAGE_ALL))
    {
        return EMBR_OS_CPU_UNKNOWN;
    }
    uint64_t ran    = pFound->ran;
    uint64_t passed = now;
    for (size_t i = 0U; i < lastCount; ++i)
    {
        // One that had more by then was another task, in the same memory.
        if (pLast[i].task == pFound->task && pLast[i].ran <= ran)
        {
            ran    -= pLast[i].ran;
            passed -= pLast[i].asked;
            break;
        }
    }
    if (passed == 0U)
    {
        return 0U;
    }
    const uint64_t permille = (ran * 1000U) / passed;
    return permille < 1000U ? (uint16_t)permille : 1000U;
}

#endif
