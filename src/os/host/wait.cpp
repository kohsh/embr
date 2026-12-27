/**
 * @file wait.cpp
 * @brief `common/port.h` on a computer.
 */

/* ==== Application Includes ================================================ */
#include "../common/port.h"

#include "HostKernel.h"
#include "HostTask.h"

using embr::os::host::HostKernel;
using embr::os::host::HostTask;

/* ==== Function Implementations ============================================ */

std::uint64_t
embrOsPortUntil
(
    std::uint32_t timeoutMs
)
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    return kernel.untilMs(timeoutMs);
}

bool
embrOsPortAwait
(
    std::uint64_t untilMs
)
{
    HostKernel &kernel = HostKernel::instance();
    kernel.aboutToWait();
    auto      held = kernel.lock();
    HostTask &self = HostTask::self();
    if (kernel.nowMs() >= untilMs)
    {
        return false;
    }
    (void)kernel.wait(held, untilMs, [&] { return self.bWoken; });
    self.bWoken = false;
    return true;
}

bool
embrOsPortIsStopping()
{
    const auto held = HostKernel::instance().lock();
    return (HostTask::self().signals & HostTask::kStop) != 0U;
}

bool
embrOsPortWake
(
    embrOsTaskRef_t task
)
{
    HostKernel &kernel           = HostKernel::instance();
    const auto  held             = kernel.lock();
    HostTask::from(task)->bWoken = true;
    kernel.changed();
    return false; // They all run anyway
}

void
embrOsPortYield
(
    bool /*bWoken*/
)
{
}
