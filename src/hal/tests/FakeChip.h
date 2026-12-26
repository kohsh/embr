/**
 * @file FakeChip.h
 * @brief Chips for testing what interrupts and tasks share (`src/hal/irq/`): one core
 *        with an interrupt at a chosen place, and two cores that are threads.
 */

#pragma once

/* ==== Application Includes ================================================ */
extern "C"
{
#include "irq/irq_port.h"
}

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace embr::hal::test
{

/**
 * @brief A chip with one core. Whatever both sides touch is behind the lock, so an
 *        interrupt can only come just before the lock is taken or just after it is
 *        given back: `injectAt` picks one of those places, counted from 0.
 */
struct OneCore
{
    int                   depth    = 0;
    int                   places   = 0;
    int                   injectAt = -1;
    bool                  bInIrq   = false;
    std::function<void()> interrupt;

    /** @brief The chip that kOneCore works on. */
    static OneCore &get()
    {
        static OneCore chip;
        return chip;
    }

    void place()
    {
        if (depth == 0 && !bInIrq && places++ == injectAt)
        {
            bInIrq = true;
            interrupt();
            bInIrq = false;
        }
    }

    /**
     * @brief Runs @p round with the interrupt at every place it has.
     * @param round Gets the chip fresh and `injectAt` set; sets a FakeInterrupt itself.
     * @return How many places there were.
     */
    static int everywhere(
        const std::function<void(int at)> &round
    )
    {
        int last = 0;
        for (int at = 0; at <= last; ++at)
        {
            get()          = OneCore{};
            get().injectAt = at;
            round(at);
            last = std::max(last, get().places);
        }
        get() = OneCore{};
        return last;
    }
};

/** @brief What OneCore's interrupt does, for as long as this exists. */
class FakeInterrupt
{
  public:
    explicit FakeInterrupt(
        std::function<void()> interrupt
    )
    {
        OneCore::get().interrupt = std::move(interrupt);
    }
    ~FakeInterrupt()
    {
        OneCore::get().interrupt = nullptr;
    }
    FakeInterrupt(const FakeInterrupt &)            = delete;
    FakeInterrupt &operator=(const FakeInterrupt &) = delete;
    FakeInterrupt(FakeInterrupt &&)                 = delete;
    FakeInterrupt &operator=(FakeInterrupt &&)      = delete;
};

/** @brief OneCore's lock. */
inline constexpr embrHalIrqPort_t kOneCore = {
    .lock =
        []
    {
        OneCore::get().place();
        OneCore::get().depth++;
        return uint32_t{0U};
    },
    .unlock =
        [](uint32_t)
    {
        OneCore::get().depth--;
        OneCore::get().place();
    },
    .core = [] { return uint32_t{0U}; },
};

/** @brief Which core this thread is, for kTwoCores. */
inline thread_local uint32_t thisCore = 0U;

/** @brief A lock between threads. */
inline std::mutex coresLock;

/** @brief A chip whose cores are threads, for ThreadSanitizer. */
inline constexpr embrHalIrqPort_t kTwoCores = {
    .lock =
        []
    {
        coresLock.lock();
        return uint32_t{0U};
    },
    .unlock =
        [](uint32_t)
    {
        coresLock.unlock();
        // Two real cores both run. These may share one, and code that waits by taking
        // the lock again and again would keep the other from getting on.
        std::this_thread::yield();
    },
    .core = [] { return thisCore; },
};

/**
 * @brief The second core: a thread that calls @p interrupt until this object goes.
 *
 * It pauses now and then. std::mutex isn't fair, and a thread that takes it again and
 * again can keep the first core out for minutes on a busy machine.
 */
class OtherCore
{
  public:
    explicit OtherCore(
        std::function<void()> interrupt
    )
    : m_thread(
          [this, interrupt = std::move(interrupt)]
          {
              thisCore = 1U;
              while (!m_bStop.load())
              {
                  for (int i = 0; i < 50; ++i)
                  {
                      interrupt();
                  }
                  std::this_thread::sleep_for(std::chrono::microseconds(1));
              }
          }
      )
    {
    }
    ~OtherCore()
    {
        m_bStop = true;
        m_thread.join();
    }
    OtherCore(const OtherCore &)            = delete;
    OtherCore &operator=(const OtherCore &) = delete;
    OtherCore(OtherCore &&)                 = delete;
    OtherCore &operator=(OtherCore &&)      = delete;

  private:
    std::atomic<bool> m_bStop{false};
    std::thread       m_thread;
};

/**
 * @brief Between starting something and stopping it: gives the other core a few turns,
 *        and in every eighth round waits until it has called back, however busy the
 *        machine is. So a test never passes because nothing happened.
 * @param before What @p calls was before the start.
 */
inline void
letOtherCoreRun(
    int                     round,
    const std::atomic<int> &calls,
    int                     before
)
{
    for (int i = 0; i < round % 8; ++i)
    {
        std::this_thread::yield();
    }
    while (round % 8 == 0 && calls.load() == before)
    {
        std::this_thread::sleep_for(std::chrono::microseconds(10));
    }
}

} // namespace embr::hal::test
