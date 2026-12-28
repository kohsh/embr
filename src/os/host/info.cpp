/**
 * @file info.cpp
 * @brief `info.h` on a computer, whose memory and time aren't the kernel's.
 */

/* ==== Application Includes ================================================ */
#include "HostKernel.h"
#include "HostTask.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/info.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstdint>
#include <vector>

using embr::os::host::HostKernel;
using embr::os::host::HostTask;

namespace
{

embrOsTaskState_t
stateOf
(
    const HostTask &task
)
{
    if (task.bEnded)
    {
        return EMBR_OS_TASK_ENDED;
    }
    return task.bWaiting ? EMBR_OS_TASK_WAITING : EMBR_OS_TASK_RUNNING;
}

} // namespace

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHeapInfo
(
    embrOsHeapInfo_t *pInfo
)
{
    if (pInfo == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = embrOsHeapInfo_t{};
    return EMBR_OS_UNSUPPORTED;
}

embrOsStatus_t
embrOsTaskStackLeft
(
    embrOsTaskRef_t task,
    std::uint32_t  *pBytes
)
{
    if (task == nullptr || pBytes == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    *pBytes = 0U;
    return EMBR_OS_UNSUPPORTED;
}

// Kernels write to the work memory, though this one doesn't.
// NOLINTBEGIN(misc-const-correctness,readability-non-const-parameter)
embrOsStatus_t
embrOsTaskList
(
    embrOsTaskInfo_t *pTasks,
    embrOsTaskWork_t *pWork,
    std::size_t       capacity,
    std::size_t      *pCount
)
// NOLINTEND(misc-const-correctness,readability-non-const-parameter)
{
    if (pTasks == nullptr || pWork == nullptr || pCount == nullptr ||
        *pCount > capacity)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    *pCount                       = 0U;
    const auto              held  = HostKernel::instance().lock();
    std::vector<HostTask *> tasks = HostTask::started();
    if (std::ranges::find(tasks, &HostTask::self()) == tasks.end())
    {
        tasks.push_back(&HostTask::self()); // main(), or a thread of a test
    }
    if (tasks.size() > capacity)
    {
        return EMBR_OS_NO_MEMORY;
    }
    for (HostTask *pTask : tasks)
    {
        embrOsTaskInfo_t &info = pTasks[(*pCount)++];
        info                   = embrOsTaskInfo_t{};
        info.task              = pTask->ref();
        (void)pTask->name.copy(info.name, sizeof info.name - 1U);
        info.state          = stateOf(*pTask);
        info.priority       = pTask->priority;
        info.cpuPermille    = EMBR_OS_CPU_UNKNOWN;
        info.stackLeftBytes = EMBR_OS_STACK_UNKNOWN;
    }
    return EMBR_OS_OK;
}

embrOsStatus_t
embrOsIdleInfo
(
    embrOsIdleInfo_t *pInfo
)
{
    if (pInfo == nullptr)
    {
        return EMBR_OS_INVALID;
    }
    *pInfo = embrOsIdleInfo_t{};
    return EMBR_OS_UNSUPPORTED;
}
