/**
 * @file HostKernel.h
 * @brief The host's kernel: one lock around everything, and one way to wait.
 *
 * Slow and simple. Each object's state is only touched under the lock, so what a test finds
 * is a fault of the program, not of this.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/kernel.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>

namespace embr::os::host
{

/** @brief The one kernel of the process. */
class HostKernel
{
  public:
    using Lock = std::unique_lock<std::mutex>;

    /** @brief The kernel. It is never destroyed, as threads may outlive main(). */
    static HostKernel &instance();

    HostKernel(const HostKernel &)            = delete;
    HostKernel &operator=(const HostKernel &) = delete;

    /** @brief Takes the lock: from here to its end nothing else happens. */
    [[nodiscard]] Lock lock();

    /** @brief With the lock: something has changed that a wait may be for. */
    void changed();

    /**
     * @brief With the lock, which others get meanwhile: waits until @p isDone.
     * @param held     lock()'s.
     * @param untilMs  When to give up, by nowMs(); UINT64_MAX is never.
     * @param isDone   Asked with the lock held.
     * @return What @p isDone said last.
     */
    bool wait(
        Lock                        &held,
        std::uint64_t                untilMs,
        const std::function<bool()> &isDone
    );

    /** @brief With the lock: the time. */
    [[nodiscard]] std::uint64_t nowMs() const;

    /** @brief With the lock: when a timeout is over, never too soon; for ever is never. */
    [[nodiscard]] std::uint64_t untilMs(std::uint32_t timeoutMs) const;

    /** @brief With the lock: whether a test moves the clock, and by how much it has. */
    void takeClockOver();
    void advanceClock(std::uint32_t ms);
    void giveClockBack();

    /** @brief With the lock: the threads that are in wait(). */
    [[nodiscard]] std::uint32_t waiting() const;

    /** @brief With the lock: embrOsHostSetRunning() and embrOsHostOnWait(). */
    void setRunning(bool bRunning);
    void setOnWait(std::function<void()> onWait);

    /** @brief Without the lock: calls what setOnWait() was given, as an interrupt. */
    void aboutToWait();

    /** @brief This thread's context. Every thread counts as a task, once the kernel runs. */
    [[nodiscard]] static embrOsContext_t context();
    static void                          beginInterrupt();
    static void                          endInterrupt();

  private:
    HostKernel();

    std::mutex                            m_mutex;
    std::condition_variable               m_changed;
    std::chrono::steady_clock::time_point m_start;
    std::uint64_t                         m_movedMs = 0U;
    std::uint32_t                         m_waiting = 0U;
    bool                                  m_isMoved = false;
    std::function<void()>                 m_onWait;
    std::atomic<bool> m_bRunning{true}; /**< Read without the lock. */
};

} // namespace embr::os::host
