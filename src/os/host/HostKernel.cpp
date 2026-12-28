/**
 * @file HostKernel.cpp
 * @brief The host's kernel.
 */

/* ==== Application Includes ================================================ */
#include "HostKernel.h"
#include "HostTask.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/time.h>

/* ==== Standard Library Includes =========================================== */
#include <utility>

namespace embr::os::host
{

namespace
{

/** @brief How many interrupts this thread plays, one in another. */
thread_local std::uint32_t interrupts = 0U;

} // namespace

/* ==== Function Implementations ============================================ */

HostKernel::HostKernel() : m_start(std::chrono::steady_clock::now())
{
}

HostKernel &
HostKernel::instance()
{
    static auto &kernel = *new HostKernel();
    return kernel;
}

HostKernel::Lock
HostKernel::lock()
{
    return Lock(m_mutex);
}

void
HostKernel::changed()
{
    m_changed.notify_all();
}

bool
HostKernel::wait
(
    Lock                        &held,
    std::uint64_t                untilMs,
    const std::function<bool()> &isDone
)
{
    ++m_waiting;
    HostTask::self().bWaiting = true;
    bool bDone                = isDone();
    while (!bDone && nowMs() < untilMs)
    {
        if (m_isMoved || untilMs == UINT64_MAX)
        {
            m_changed.wait(held); // Moving the clock is a change, too
        }
        else
        {
            m_changed.wait_until(
                held, m_start + std::chrono::milliseconds(untilMs)
            );
        }
        bDone = isDone();
    }
    --m_waiting;
    HostTask::self().bWaiting = false;
    return bDone;
}

std::uint64_t
HostKernel::nowMs() const
{
    if (m_isMoved)
    {
        return m_movedMs;
    }
    const auto passed = std::chrono::steady_clock::now() - m_start;
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(passed).count()
    );
}

std::uint64_t
HostKernel::untilMs
(
    std::uint32_t timeoutMs
) const
{
    if (timeoutMs == EMBR_OS_WAIT_FOREVER)
    {
        return UINT64_MAX;
    }
    // One more: the current millisecond is already partly over.
    return nowMs() + timeoutMs + (timeoutMs != 0U ? 1U : 0U);
}

void
HostKernel::takeClockOver()
{
    m_isMoved = true;
    m_movedMs = 0U;
    changed();
}

void
HostKernel::advanceClock
(
    std::uint32_t ms
)
{
    m_movedMs += ms;
    changed();
}

void
HostKernel::giveClockBack()
{
    m_isMoved = false;
    changed();
}

std::uint32_t
HostKernel::waiting() const
{
    return m_waiting;
}

void
HostKernel::setRunning
(
    bool bRunning
)
{
    m_bRunning = bRunning;
}

void
HostKernel::setOnWait
(
    std::function<void()> onWait
)
{
    m_onWait = std::move(onWait);
}

void
HostKernel::aboutToWait()
{
    std::function<void()> onWait;
    {
        const auto held = lock();
        onWait          = m_onWait;
    }
    if (onWait)
    {
        beginInterrupt();
        onWait();
        endInterrupt();
    }
}

embrOsContext_t
HostKernel::context()
{
    if (interrupts != 0U)
    {
        return EMBR_OS_CONTEXT_INTERRUPT;
    }
    return instance().m_bRunning ? EMBR_OS_CONTEXT_TASK
                                 : EMBR_OS_CONTEXT_STARTUP;
}

void
HostKernel::beginInterrupt()
{
    ++interrupts;
}

void
HostKernel::endInterrupt()
{
    --interrupts;
}

} // namespace embr::os::host
