/**
 * @file none.c
 * @brief `embr::os` on a chip without an OS: nothing runs beside the program, so nothing can
 *        wait, and there is nobody to lock out but interrupts. What needs no waiting works:
 *        semaphores, events, queues, streams and pools between interrupts and the program.
 */

/* ==== Application Includes ================================================ */
#include "../common/port.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>
#include <embr/os/mutex.h>
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define MSTATUS_MIE 0x8U

/* ==== Function Implementations: The Kernel ================================ */

embrOsContext_t
embrOsContext
(
    void
)
{
#if defined(__arm__)
    uint32_t ipsr = 0U;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    return ipsr != 0U ? EMBR_OS_CONTEXT_INTERRUPT : EMBR_OS_CONTEXT_STARTUP;
#else
    return EMBR_OS_CONTEXT_STARTUP; // Either way, it can't wait
#endif
}

embrOsStatus_t
embrOsKernelRun
(
    void
)
{
    return EMBR_OS_UNSUPPORTED;
}

void
embrOsOnFatal
(
    embrOsFatalFn_t handler,
    void           *pCtx
)
{
    (void)handler;
    (void)pCtx;
}

/* ==== Function Implementations: Time ====================================== */

uint64_t
embrOsNowMs64
(
    void
)
{
    return 0U; // Since the kernel started, which it hasn't
}

embrOsStatus_t
embrOsSleepMs
(
    uint32_t ms
)
{
    (void)ms;
    return EMBR_OS_CONTEXT;
}

embrOsStatus_t
embrOsSleepUntilNext
(
    uint64_t *pNextMs,
    uint32_t  periodMs
)
{
    (void)pNextMs;
    (void)periodMs;
    return EMBR_OS_CONTEXT;
}

/* ==== Function Implementations: Tasks ===================================== */

embrOsStatus_t
embrOsTaskStart
(
    embrOsTaskObj_t          *pTask,
    const embrOsTaskConfig_t *pCfg,
    void                     *pStack,
    size_t                    stackBytes
)
{
    (void)pTask;
    (void)pCfg;
    (void)pStack;
    (void)stackBytes;
    return EMBR_OS_UNSUPPORTED;
}

embrOsTaskRef_t
embrOsTaskSelf
(
    void
)
{
    return NULL;
}

uint8_t
embrOsTaskPriority
(
    embrOsTaskRef_t task
)
{
    (void)task;
    return 0U;
}

embrOsStatus_t
embrOsTaskSignal
(
    embrOsTaskRef_t task,
    uint32_t        bits
)
{
    (void)task;
    (void)bits;
    return EMBR_OS_INVALID; // There are none
}

/* ==== Function Implementations: Locks ===================================== */

embrOsStatus_t
embrOsMutexInit
(
    embrOsMutexObj_t *pMutex,
    embrOsMutexKind_t kind
)
{
    if (pMutex == NULL)
    {
        return EMBR_OS_INVALID;
    }
    pMutex->storage[0] = (uint64_t)kind;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexLock
(
    embrOsMutexObj_t *pMutex,
    uint32_t          timeoutMs
)
{
    (void)timeoutMs;
    return pMutex != NULL && pMutex->storage[0] != 0U ? EMBR_OS_OK
                                                      : EMBR_OS_INVALID;
}

embrOsStatus_t
embrOsMutexUnlock
(
    embrOsMutexObj_t *pMutex
)
{
    return embrOsMutexLock(pMutex, 0U);
}

void
embrOsSpinLockInit
(
    embrOsSpinLock_t *pLock
)
{
    *pLock = (embrOsSpinLock_t){0};
}

embrOsSpinState_t
embrOsSpinLockTake
(
    embrOsSpinLock_t *pLock
)
{
    (void)pLock;
    uint32_t state = 0U;
#if defined(__arm__)
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(state)::"memory");
#elif defined(__riscv)
    __asm volatile("csrrci %0, mstatus, 8" : "=r"(state)::"memory");
#elif defined(__XTENSA__)
    __asm volatile("rsil %0, 15" : "=a"(state)::"memory");
#endif
    return state;
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t state
)
{
    (void)pLock;
#if defined(__arm__)
    __asm volatile("msr primask, %0" ::"r"(state) : "memory");
#elif defined(__riscv)
    __asm volatile("csrs mstatus, %0" ::"r"(state & MSTATUS_MIE) : "memory");
#elif defined(__XTENSA__)
    __asm volatile("wsr %0, ps\n rsync" ::"a"(state) : "memory");
#endif
}

/* ==== Function Implementations: Waiting =================================== */

uint64_t
embrOsPortUntil
(
    uint32_t timeoutMs
)
{
    (void)timeoutMs;
    return 0U;
}

bool
embrOsPortAwait
(
    uint64_t untilMs
)
{
    (void)untilMs;
    return false;
}

bool
embrOsPortIsStopping
(
    void
)
{
    return false;
}

bool
embrOsPortWake
(
    embrOsTaskRef_t task
)
{
    (void)task;
    return false;
}

void
embrOsPortYield
(
    bool bWoken
)
{
    (void)bWoken;
}
