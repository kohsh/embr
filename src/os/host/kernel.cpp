/**
 * @file kernel.cpp
 * @brief `kernel.h`, `time.h` and `host.h` on a computer.
 */

/* ==== Application Includes ================================================ */
#include "HostKernel.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/host.h>
#include <embr/os/time.h>

using embr::os::host::HostKernel;

/* ==== Function Implementations: The Kernel ================================ */

embrOsContext_t
embrOsContext()
{
    return HostKernel::context();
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
    HostKernel &kernel = HostKernel::instance();
    auto        held   = kernel.lock();
    // One more: the current millisecond is already partly over.
    const std::uint64_t until =
        ms == EMBR_OS_WAIT_FOREVER ? UINT64_MAX
                                   : kernel.nowMs() + ms + (ms != 0U ? 1U : 0U);
    (void)kernel.wait(held, until, [] { return false; });
    return EMBR_OS_OK;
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
    auto        held    = kernel.lock();
    (void)kernel.wait(held, *pNextMs, [] { return false; });
    return EMBR_OS_OK;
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
embrOsHostInterruptBegin()
{
    HostKernel::beginInterrupt();
}

void
embrOsHostInterruptEnd()
{
    HostKernel::endInterrupt();
}
