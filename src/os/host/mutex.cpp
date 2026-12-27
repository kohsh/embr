/**
 * @file mutex.cpp
 * @brief `mutex.h` on a computer.
 */

/* ==== Application Includes ================================================ */
#include "HostKernel.h"
#include "HostTask.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/mutex.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <new>
#include <thread>

namespace embr::os::host
{

namespace
{

/** @brief One that waits, on its own stack. */
struct Waiter
{
    std::uint8_t priority;
    Waiter      *pNext;
};

struct MutexStorage
{
    std::uint32_t kind; /**< An embrOsMutexKind_t; 0 when it isn't set up. */
    std::uint32_t depth;
    HostTask     *pOwner;
    Waiter       *pWaiters; /**< In the order they came. */
};
static_assert(sizeof(MutexStorage) <= EMBR_OS_MUTEX_STORAGE_SIZE);

MutexStorage &
storageOf
(
    embrOsMutexObj_t *pMutex
)
{
    return *std::launder(reinterpret_cast<MutexStorage *>(pMutex->storage));
}

/** @brief The highest priority; the first of several. */
const Waiter *
nextOf
(
    const MutexStorage &mutex
)
{
    const Waiter *pBest = mutex.pWaiters;
    for (const Waiter *p = pBest; p != nullptr; p = p->pNext)
    {
        pBest = p->priority > pBest->priority ? p : pBest;
    }
    return pBest;
}

std::atomic<std::uint32_t> &
flagOf
(
    embrOsSpinLock_t *pLock
)
{
    static_assert(
        sizeof(std::atomic<std::uint32_t>) <= sizeof(embrOsSpinLock_t)
    );
    return *std::launder(
        reinterpret_cast<std::atomic<std::uint32_t> *>(pLock->storage)
    );
}

} // namespace

} // namespace embr::os::host

using namespace embr::os::host;

/* ==== Function Implementations: Mutex ===================================== */

embrOsStatus_t
embrOsMutexInit
(
    embrOsMutexObj_t *pMutex,
    embrOsMutexKind_t kind
)
{
    if (pMutex == nullptr ||
        (kind != EMBR_OS_MUTEX_PLAIN && kind != EMBR_OS_MUTEX_RECURSIVE))
    {
        return EMBR_OS_INVALID;
    }
    if (embrOsContext() == EMBR_OS_CONTEXT_INTERRUPT)
    {
        return EMBR_OS_CONTEXT;
    }
    const auto held   = HostKernel::instance().lock();
    storageOf(pMutex) = MutexStorage{
        .kind     = static_cast<std::uint32_t>(kind),
        .depth    = 0U,
        .pOwner   = nullptr,
        .pWaiters = nullptr,
    };
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexDeinit
(
    embrOsMutexObj_t *pMutex
)
{
    if (pMutex == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    const auto    held  = HostKernel::instance().lock();
    MutexStorage &mutex = storageOf(pMutex);
    if (mutex.kind == 0)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    if (mutex.pOwner != nullptr)
    {
        return EMBR_OS_INVALID;
    }
    mutex.kind = 0U; // Not set up any more
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexLock
(
    embrOsMutexObj_t *pMutex,
    std::uint32_t     timeoutMs
)
{
    if (pMutex == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    HostKernel   &kernel = HostKernel::instance();
    auto          held   = kernel.lock();
    MutexStorage &mutex  = storageOf(pMutex);
    if (mutex.kind == 0)
    {
        return EMBR_OS_INVALID;
    }
    if (const embrOsContext_t context = embrOsContext();
        context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    HostTask &self = HostTask::self();
    if (mutex.pOwner == &self)
    {
        if (mutex.kind != EMBR_OS_MUTEX_RECURSIVE)
        {
            return EMBR_OS_INVALID;
        }
        ++mutex.depth;
        return EMBR_OS_OK;
    }
    Waiter   waiter{.priority = self.priority, .pNext = nullptr};
    Waiter **ppAt = &mutex.pWaiters;
    while (*ppAt != nullptr)
    {
        ppAt = &(*ppAt)->pNext;
    }
    *ppAt = &waiter;
    if (mutex.pOwner != nullptr)
    {
        mutex.pOwner->priority =
            std::max(mutex.pOwner->priority, self.priority);
    }
    const bool bMine = kernel.wait(
        held, kernel.untilMs(timeoutMs),
        [&] { return mutex.pOwner == nullptr && nextOf(mutex) == &waiter; }
    );
    for (ppAt = &mutex.pWaiters; *ppAt != &waiter; ppAt = &(*ppAt)->pNext)
    {
    }
    *ppAt = waiter.pNext;
    if (!bMine)
    {
        kernel.changed(); // Another one may be the next now
        return EMBR_OS_TIMEOUT;
    }
    mutex.pOwner = &self;
    mutex.depth  = 1U;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsMutexUnlock
(
    embrOsMutexObj_t *pMutex
)
{
    if (pMutex == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    HostKernel   &kernel = HostKernel::instance();
    const auto    held   = kernel.lock();
    MutexStorage &mutex  = storageOf(pMutex);
    if (mutex.kind == 0)
    {
        return EMBR_OS_INVALID;
    }
    if (const embrOsContext_t context = embrOsContext();
        context != EMBR_OS_CONTEXT_TASK)
    {
        return context == EMBR_OS_CONTEXT_STARTUP ? EMBR_OS_OK
                                                  : EMBR_OS_CONTEXT;
    }
    HostTask &self = HostTask::self();
    if (mutex.pOwner != &self)
    {
        return EMBR_OS_INVALID;
    }
    if (--mutex.depth == 0U)
    {
        mutex.pOwner  = nullptr;
        self.priority = self.base;
        kernel.changed();
    }
    return EMBR_OS_OK;
}

/* ==== Function Implementations: Spin Lock ================================= */

void
embrOsSpinLockInit
(
    embrOsSpinLock_t *pLock
)
{
    new (pLock->storage) std::atomic<std::uint32_t>(0U);
}

embrOsSpinState_t
embrOsSpinLockTake
(
    embrOsSpinLock_t *pLock
)
{
    while (flagOf(pLock).exchange(1U, std::memory_order_acquire) != 0U)
    {
        std::this_thread::yield();
    }
    return 0U;
}

void
embrOsSpinLockGive
(
    embrOsSpinLock_t *pLock,
    embrOsSpinState_t /*state*/
)
{
    flagOf(pLock).store(0U, std::memory_order_release);
}
