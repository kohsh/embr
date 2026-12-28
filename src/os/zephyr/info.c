/**
 * @file info.c
 * @brief `info.h` on Zephyr, but for the list of tasks.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>

/* ==== System Includes ===================================================== */
#include <zephyr/kernel_structs.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHeapInfo
(
    embrOsHeapInfo_t *pInfo
)
{
    if (pInfo == NULL)
    {
        return EMBR_OS_INVALID;
    }
    // A program has any number of heaps, and none tells its largest free block.
    *pInfo = (embrOsHeapInfo_t){0};
    return EMBR_OS_UNSUPPORTED;
}

embrOsStatus_t
embrOsTaskStackLeft
(
    embrOsTaskRef_t task,
    uint32_t       *pBytes
)
{
    if (task == NULL || pBytes == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pBytes = 0U;
#if defined(CONFIG_INIT_STACKS) && defined(CONFIG_THREAD_STACK_INFO)
    size_t left = 0U;
    if (k_thread_stack_space_get((k_tid_t)task, &left) == 0)
    {
        *pBytes = (uint32_t)left;
        return EMBR_OS_OK;
    }
#endif
    return EMBR_OS_UNSUPPORTED;
}

embrOsStatus_t
embrOsIdleInfo
(
    embrOsIdleInfo_t *pInfo
)
{
    if (pInfo == NULL)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = (embrOsIdleInfo_t){0};
#if defined(CONFIG_SCHED_THREAD_USAGE_ALL) &&                                  \
    defined(CONFIG_SCHED_THREAD_USAGE_ANALYSIS) &&                             \
    !defined(CONFIG_THREAD_RUNTIME_STATS_USE_TIMING_FUNCTIONS)
    uint64_t cycles = 0U;
    for (unsigned int cpu = 0U; cpu < arch_num_cpus(); ++cpu)
    {
        k_thread_runtime_stats_t stats;
        if (k_thread_runtime_stats_cpu_get((int)cpu, &stats) == 0)
        {
            cycles += stats.idle_cycles;
        }
        pInfo->wakeUps += _kernel.cpus[cpu].idle_thread->base.usage.num_windows;
    }
    pInfo->asleepUs = k_cyc_to_us_floor64(cycles);
    return EMBR_OS_OK;
#else
    return EMBR_OS_UNSUPPORTED;
#endif
}
