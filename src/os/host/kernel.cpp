/**
 * @file kernel.cpp
 * @brief `kernel.h`, `time.h` and `host.h` on a computer.
 */

/* ==== Application Includes ================================================ */
#include "../common/port.h"
#include "HostKernel.h"
#include "HostTask.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/host.h>
#include <embr/os/time.h>

using embr::os::host::HostKernel;
using embr::os::host::HostTask;

namespace
{

/** @brief Waits, unless and until the task is asked to stop. */
embrOsStatus_t
sleepUntil
(
    HostKernel::Lock &held,
    std::uint64_t     untilMs
)
{
    const HostTask &self  = HostTask::self();
    const bool      bStop = HostKernel::instance().wait(
        held, untilMs, [&] { return (self.signals & HostTask::kStop) != 0U; }
    );
    return bStop ? EMBR_OS_DELETED : EMBR_OS_OK;
}

} // namespace

/* ==== Function Implementations: The Kernel ================================ */

embrOsContext_t
embrOsContext()
{
    return HostKernel::context();
}

void
embrOsOnFatal
(
    embrOsFatalFn_t /*handler*/,
    void * /*pCtx*/
)
{
    // The computer's own means find such faults: sanitizers and guard pages
}

embrOsStatus_t
embrOsKernelRun()
{
    return EMBR_OS_OK; // Threads run from the moment they are started
}

/* ==== Function Implementations: Time ====================================== */

std::uint64_t
embrOsNowMs64()
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    return kernel.nowMs();
}

embrOsStatus_t
embrOsSleepMs
(
    std::uint32_t ms
)
{
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    HostKernel         &kernel = HostKernel::instance();
    const std::uint64_t untilMs =
        embrOsPortUntil(ms); // From now, not from after the hook
    kernel.aboutToWait();
    auto held = kernel.lock();
    return sleepUntil(held, untilMs);
}

embrOsStatus_t
embrOsSleepUntilNext
(
    std::uint64_t *pNextMs,
    std::uint32_t  periodMs
)
{
    if (pNextMs == nullptr || periodMs == 0U)
    {
        return EMBR_OS_INVALID;
    }
    if (!embrOsCanWait())
    {
        return EMBR_OS_CONTEXT;
    }
    *pNextMs           += periodMs;
    HostKernel &kernel  = HostKernel::instance();
    kernel.aboutToWait();
    auto held = kernel.lock();
    return sleepUntil(held, *pNextMs);
}

/* ==== Function Implementations: For Tests ================================= */

void
embrOsHostClockTakeOver()
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    kernel.takeClockOver();
}

void
embrOsHostClockAdvance
(
    std::uint32_t ms
)
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    kernel.advanceClock(ms);
}

void
embrOsHostClockGiveBack()
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    kernel.giveClockBack();
}

std::uint32_t
embrOsHostWaiting()
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    return kernel.waiting();
}

void
embrOsHostSetRunning
(
    bool bRunning
)
{
    HostKernel::instance().setRunning(bRunning);
}

void
embrOsHostOnWait
(
    void (*fn)(void *),
    void *pCtx
)
{
    HostKernel &kernel = HostKernel::instance();
    const auto  held   = kernel.lock();
    kernel.setOnWait(
        fn == nullptr ? std::function<void()>() : [fn, pCtx] { fn(pCtx); }
    );
}

void
embrOsHostInterruptBegin()
{
    HostKernel::beginInterrupt();
}

void
embrOsHostInterruptEnd()
{
    HostKernel::endInterrupt();
}
