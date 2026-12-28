/**
 * @file task.c
 * @brief `task.h` on Zephyr.
 */

/* ==== Application Includes ================================================ */
#include "port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/task.h>

/* ==== System Includes ===================================================== */
#include <zephyr/sys/util.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define MIN_STACK_BYTES 256U

/* ==== Internal Types ====================================================== */

typedef struct taskStorage
{
    struct k_thread    thread;
    embrOsPortThread_t signals;
    k_tid_t           handle; /**< NULL when not started, and after the join. */
    embrOsTaskEntry_t entry;
    void             *pArg;
} taskStorage_t;

_Static_assert(
    sizeof(taskStorage_t) <= EMBR_OS_TASK_STORAGE_SIZE,
    "CONFIG_EMBR_OS_TASK_STORAGE_SIZE is too small"
);
_Static_assert(
    EMBR_OS_TASK_STORAGE_SIZE % 16U == 0U,
    "CONFIG_EMBR_OS_TASK_STORAGE_SIZE must be a multiple of 16"
);
_Static_assert(
    _Alignof(taskStorage_t) <= 16U,
    "this chip's k_thread needs a greater alignment than an embrOsTaskObj_t has"
);
_Static_assert(
    EMBR_OS_PRIORITY_REALTIME <= K_LOWEST_APPLICATION_THREAD_PRIO,
    "embr::os needs CONFIG_NUM_PREEMPT_PRIORITIES of 6 or more"
);

/* ==== Forward Declarations ================================================ */

static void           s_run(void *pStorage, void *pUnused1, void *pUnused2);
static embrOsStatus_t s_notify(embrOsTaskRef_t task, uint32_t bits);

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
        pStack == NULL || pCfg->priority > EMBR_OS_PRIORITY_MOST)
    {
        return EMBR_OS_INVALID;
    }
    // Zephyr wants its stacks aligned for the guard below them, which is part of them. The
    // caller's is a plain buffer: use what fits in it.
    const uintptr_t start =
        ROUND_UP((uintptr_t)pStack, Z_KERNEL_STACK_OBJ_ALIGN);
    const uintptr_t end =
        ROUND_DOWN((uintptr_t)pStack + stackBytes, Z_KERNEL_STACK_OBJ_ALIGN);
    if (end < start + K_KERNEL_STACK_RESERVED + MIN_STACK_BYTES)
    {
        return EMBR_OS_NO_MEMORY;
    }
    if (pCfg->core > arch_num_cpus() ||
        (pCfg->core != EMBR_OS_ANY_CORE && arch_num_cpus() > 1U &&
         !IS_ENABLED(CONFIG_SCHED_CPU_MASK)))
    {
        return EMBR_OS_UNSUPPORTED;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    taskStorage_t *pHw = (taskStorage_t *)(void *)pTask->storage;
    if (pHw->handle != NULL)
    {
        return EMBR_OS_INVALID;
    }
    pHw->entry     = pCfg->entry;
    pHw->pArg      = pCfg->pArg;
    k_tid_t thread = k_thread_create(
        &pHw->thread, (k_thread_stack_t *)start,
        end - start - K_KERNEL_STACK_RESERVED, s_run, pHw, NULL, NULL,
        embrOsPortToKernel(pCfg->priority),
        IS_ENABLED(CONFIG_FPU_SHARING) ? K_FP_REGS : 0U, K_FOREVER
    );
#ifdef CONFIG_THREAD_NAME
    (void)k_thread_name_set(thread, pCfg->pName != NULL ? pCfg->pName : "");
#endif
#ifdef CONFIG_SCHED_CPU_MASK
    if (pCfg->core != EMBR_OS_ANY_CORE)
    {
        (void)k_thread_cpu_pin(thread, (int)pCfg->core - 1);
    }
#endif
    embrOsPortAddThread(&pHw->signals, thread);
    pHw->handle = thread; // It may run, and end, before the next call returns
    k_thread_start(thread);
    return EMBR_OS_OK;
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
    if (pHw->handle == NULL || pHw->handle == k_current_get())
    {
        return EMBR_OS_INVALID;
    }
    if (k_thread_join(pHw->handle, embrOsPortTimeout(timeoutMs)) != 0)
    {
        return EMBR_OS_TIMEOUT;
    }
    embrOsPortRemoveThread(&pHw->signals);
    pHw->handle = NULL;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskRequestStop
(
    embrOsTaskRef_t task
)
{
    return s_notify(task, EMBR_OS_SIGNAL_STOP);
}

bool
embrOsTaskShouldStop
(
    void
)
{
    return embrOsCanWait() && embrOsPortIsStopping();
}

/* ==== Function Implementations: Who ======================================= */

embrOsTaskRef_t
embrOsTaskSelf
(
    void
)
{
    return embrOsCanWait() ? (embrOsTaskRef_t)k_current_get() : NULL;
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
    if (bits == 0U || (bits & ~EMBR_OS_SIGNALS_ALL) != 0U)
    {
        return EMBR_OS_INVALID;
    }
    return s_notify(task, bits);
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
    const uint64_t untilMs = embrOsPortUntil(timeoutMs);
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
        if (!embrOsPortAwait(untilMs))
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
        k_yield();
    }
}

embrOsStatus_t
embrOsTaskSetPriority
(
    embrOsTaskRef_t task,
    uint8_t         priority
)
{
    if (task == NULL || priority > EMBR_OS_PRIORITY_MOST)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    if (embrOsPortHoldsMutex((k_tid_t)task))
    {
        return EMBR_OS_UNSUPPORTED; // Zephyr would undo it at the unlock
    }
    k_thread_priority_set((k_tid_t)task, embrOsPortToKernel(priority));
    return EMBR_OS_OK;
}

uint8_t
embrOsTaskPriority
(
    embrOsTaskRef_t task
)
{
    return task == NULL
               ? 0U
               : embrOsPortFromKernel(k_thread_priority_get((k_tid_t)task));
}

/* ==== Static Function Implementations ===================================== */

/** @brief The thread. When it returns, Zephyr ends it, and embrOsTaskJoin() is over. */
static void
s_run
(
    void *pStorage,
    void *pUnused1,
    void *pUnused2
)
{
    (void)pUnused1;
    (void)pUnused2;
    const taskStorage_t *pHw = (const taskStorage_t *)pStorage;
    pHw->entry(pHw->pArg);
}

static embrOsStatus_t
s_notify
(
    embrOsTaskRef_t task,
    uint32_t        bits
)
{
    if (task == NULL)
    {
        return EMBR_OS_INVALID;
    }
    bool bWaited = false;
    if (!embrOsPortNotify((k_tid_t)task, bits, &bWaited))
    {
        return EMBR_OS_NO_MEMORY;
    }
    embrOsPortYield(bWaited);
    return EMBR_OS_OK;
}
