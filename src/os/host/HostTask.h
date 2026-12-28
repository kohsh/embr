/**
 * @file HostTask.h
 * @brief What the host's kernel knows of a task, which is any thread.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/os/task.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <vector>

namespace embr::os::host
{

/** @brief A task. Everything in it is under the kernel's lock. */
struct HostTask
{
    static constexpr std::uint32_t kStop = 1U << 31U;

    std::uint32_t signals = 0U;
    bool          bWoken  = false; /**< Ends its next embrOsPortAwait(). */
    std::uint8_t  base    = EMBR_OS_PRIORITY_NORMAL; /**< As configured. */
    std::uint8_t  priority =
        EMBR_OS_PRIORITY_NORMAL;  /**< With what a mutex lent it. */
    bool        bWaiting = false; /**< In HostKernel::wait(). */
    bool        bEnded   = false;
    std::string name;

    /** @brief The thread that asks. Threads that the kernel didn't start get one, too. */
    static HostTask &self();

    /** @brief For a thread that the kernel starts: its task is @p task. */
    static void adopt(HostTask &task);

    [[nodiscard]] embrOsTaskRef_t ref();
    static HostTask              *from(embrOsTaskRef_t task);

    /** @brief The tasks that the kernel has started and nobody has joined yet. */
    static std::vector<HostTask *> &started();
};

} // namespace embr::os::host
