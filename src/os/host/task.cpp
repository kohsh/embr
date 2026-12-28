/**
 * @file task.cpp
 * @brief `task.h` on a computer: each task is a thread. Priorities order those that wait, and
 *        nothing else: all tasks run at once.
 */

/* ==== Application Includes ================================================ */
#include "HostKernel.h"
#include "HostTask.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <new>
#include <thread>

namespace embr::os::host
{

namespace
{

constexpr std::uint8_t kPriorities =
    7U; /**< As in Embr's FreeRTOS configuration. */
constexpr std::size_t kMinStackBytes = 256U;

thread_local HostTask  ownTask;
thread_local HostTask *pCurrentTask = nullptr;

/** @brief What an embrOsTaskObj_t holds. All zero when it isn't started. */
struct Started
{
    HostTask    task;
    std::thread thread;
};

struct TaskStorage
{
    Started *pStarted;
};
static_assert(sizeof(TaskStorage) <= EMBR_OS_TASK_STORAGE_SIZE);

TaskStorage &
storageOf
(
    embrOsTaskObj_t *pTask
)
{
    return *std::launder(reinterpret_cast<TaskStorage *>(pTask->storage));
}

} // namespace

/* ==== Function Implementations: HostTask ================================== */

HostTask &
HostTask::self()
{
    return pCurrentTask != nullptr ? *pCurrentTask : ownTask;
}

void
HostTask::adopt
(
    HostTask &task
)
{
    pCurrentTask = &task;
}

embrOsTaskRef_t
HostTask::ref()
{
    return reinterpret_cast<embrOsTaskRef_t>(this);
}

HostTask *
HostTask::from
(
    embrOsTaskRef_t task
)
{
    return reinterpret_cast<HostTask *>(task);
}

std::vector<HostTask *> &
HostTask::started()
{
    static auto *pTasks =
        new std::vector<HostTask *>; // As the kernel: for ever
    return *pTasks;
}

} // namespace embr::os::host

using embr::os::host::HostKernel;
using embr::os::host::HostTask;
using embr::os::host::kMinStackBytes;
using embr::os::host::kPriorities;
using embr::os::host::Started;
using embr::os::host::storageOf;

/* ==== Function Implementations: Start and End ============================= */

// Kernels write to the stack, though this one doesn't.
// NOLINTBEGIN(misc-const-correctness,readability-non-const-parameter)
embrOsStatus_t
embrOsTaskStart
(
    embrOsTaskObj_t          *pTask,
    const embrOsTaskConfig_t *pCfg,
    void                     *pStack,
    std::size_t               stackBytes
)
// NOLINTEND(misc-const-correctness,readability-non-const-parameter)
{
    if (pTask == nullptr || pCfg == nullptr || pCfg->entry == nullptr ||
        pStack == nullptr || pCfg->priority >= kPriorities)
    {
        return EMBR_OS_INVALID;
    }
    if (stackBytes < kMinStackBytes)
    {
        return EMBR_OS_NO_MEMORY;
    }
    if (pCfg->core > 1U)
    {
        return EMBR_OS_UNSUPPORTED; // One core, as far as a program can tell
    }
    if (embrOsContext() == EMBR_OS_CONTEXT_INTERRUPT)
    {
        return EMBR_OS_CONTEXT;
    }
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    if (storageOf(pTask).pStarted != nullptr)
    {
        return EMBR_OS_INVALID;
    }
    auto *pStarted          = new Started;
    pStarted->task.base     = pCfg->priority;
    pStarted->task.priority = pCfg->priority;
    pStarted->task.name     = pCfg->pName != nullptr ? pCfg->pName : "";
    HostTask::started().push_back(&pStarted->task);
    storageOf(pTask).pStarted = pStarted;
    pStarted->thread          = std::thread(
        [pStarted, entry = pCfg->entry, pArg = pCfg->pArg]
        {
            HostTask::adopt(pStarted->task);
            entry(pArg);
            HostKernel &own       = HostKernel::instance();
            const auto  ownHeld   = own.lock();
            pStarted->task.bEnded = true;
            own.changed();
        }
    );
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskJoin
(
    embrOsTaskObj_t *pTask,
    std::uint32_t    timeoutMs
)
{
    if (pTask == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    HostKernel &kernel   = HostKernel::instance();
    auto        held     = kernel.lock();
    Started    *pStarted = storageOf(pTask).pStarted;
    if (pStarted == nullptr || &pStarted->task == &HostTask::self())
    {
        return EMBR_OS_INVALID;
    }
    if (!kernel.wait(
            held, kernel.untilMs(timeoutMs),
            [&] { return pStarted->task.bEnded; }
        ))
    {
        return EMBR_OS_TIMEOUT;
    }
    storageOf(pTask).pStarted = nullptr;
    std::erase(HostTask::started(), &pStarted->task);
    held.unlock();
    pStarted->thread.join();
    delete pStarted;
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskRequestStop
(
    embrOsTaskRef_t task
)
{
    if (task == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    HostKernel &kernel             = HostKernel::instance();
    const auto  held               = kernel.lock();
    HostTask::from(task)->signals |= HostTask::kStop;
    HostTask::from(task)->bWoken   = true;
    kernel.changed();
    return EMBR_OS_OK;
}

bool
embrOsTaskShouldStop()
{
    const auto held = HostKernel::instance().lock();
    return embrOsCanWait() &&
           (HostTask::self().signals & HostTask::kStop) != 0U;
}

/* ==== Function Implementations: Who ======================================= */

embrOsTaskRef_t
embrOsTaskSelf()
{
    return embrOsCanWait() ? HostTask::self().ref() : nullptr;
}

embrOsTaskRef_t
embrOsTaskRef
(
    embrOsTaskObj_t *pTask
)
{
    if (pTask == nullptr)
    {
        return nullptr;
    }
    const auto held     = HostKernel::instance().lock();
    Started   *pStarted = storageOf(pTask).pStarted;
    return pStarted == nullptr ? nullptr : pStarted->task.ref();
}

/* ==== Function Implementations: Signals =================================== */

embrOsStatus_t
embrOsTaskSignal
(
    embrOsTaskRef_t task,
    std::uint32_t   bits
)
{
    if (task == nullptr || bits == 0U || (bits & ~EMBR_OS_SIGNALS_ALL) != 0U)
    {
        return EMBR_OS_INVALID;
    }
    HostKernel &kernel             = HostKernel::instance();
    const auto  held               = kernel.lock();
    HostTask::from(task)->signals |= bits;
    HostTask::from(task)->bWoken   = true;
    kernel.changed();
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsTaskWaitSignal
(
    std::uint32_t  mask,
    std::uint32_t *pBits,
    std::uint32_t  timeoutMs
)
{
    if (pBits != nullptr)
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
    HostKernel &kernel = HostKernel::instance();
    auto        held   = kernel.lock();
    HostTask   &self   = HostTask::self();
    (void)kernel.wait(
        held, kernel.untilMs(timeoutMs),
        [&] { return (self.signals & (mask | HostTask::kStop)) != 0U; }
    );
    if ((self.signals & HostTask::kStop) != 0U)
    {
        return EMBR_OS_DELETED;
    }
    const std::uint32_t taken = self.signals & mask;
    if (taken == 0U)
    {
        return EMBR_OS_TIMEOUT;
    }
    self.signals &= ~taken;
    if (pBits != nullptr)
    {
        *pBits = taken;
    }
    return EMBR_OS_OK;
}

/* ==== Function Implementations: Priority ================================== */

void
embrOsTaskYield()
{
    std::this_thread::yield();
}

embrOsStatus_t
embrOsTaskSetPriority
(
    embrOsTaskRef_t task,
    std::uint8_t    priority
)
{
    if (task == nullptr || priority >= kPriorities)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    const auto held                = HostKernel::instance().lock();
    HostTask::from(task)->base     = priority;
    HostTask::from(task)->priority = priority;
    return EMBR_OS_OK;
}

std::uint8_t
embrOsTaskPriority
(
    embrOsTaskRef_t task
)
{
    const auto held = HostKernel::instance().lock();
    return task == nullptr ? std::uint8_t{0U} : HostTask::from(task)->priority;
}
