/**
 * @file FakeChip.h
 * @brief Chips for testing what interrupts and tasks share (`src/hal/irq/`): one core
 *        with an interrupt at a chosen place, and two cores that are threads.
 */

#pragma once

/* ==== Application Includes ================================================ */
extern "C"
{
#include "../irq/irq_port.h"
}

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstdint>
#include <functional>
#include <mutex>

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
        static OneCore s_chip;
        return s_chip;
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
     * @param round Gets the chip fresh and `injectAt` set; sets `interrupt` itself.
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
inline thread_local uint32_t t_core =
    0U; // NOLINT(readability-identifier-naming)

/** @brief A lock between threads. */
inline std::mutex g_coresLock; // NOLINT(readability-identifier-naming)

/** @brief A chip whose cores are threads, for ThreadSanitizer. */
inline constexpr embrHalIrqPort_t kTwoCores = {
    .lock =
        []
    {
        g_coresLock.lock();
        return uint32_t{0U};
    },
    .unlock = [](uint32_t) { g_coresLock.unlock(); },
    .core   = [] { return t_core; },
};

} // namespace embr::hal::test
