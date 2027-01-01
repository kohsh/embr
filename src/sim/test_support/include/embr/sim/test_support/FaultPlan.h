/**
 * @file FaultPlan.h
 * @ingroup embr_sim_test_support
 * @brief Test utility: which calls of a test double fail, and how.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>

namespace embr::test_support
{

/**
 * @brief "Fail call N of operation X with error E", for a test double.
 *
 * The double names its operations and asks next() once in each of them; the
 * test plans the failures. Calls count from 1, each operation on its own. Any
 * thread may call any member.
 *
 * @code
 * // In the double:
 * bool write(std::span<const uint8_t> data)
 * {
 *     return !m_faults.next("write");
 * }
 *
 * // In the test: the third write fails.
 * faults.failCall("write", 3);
 * @endcode
 *
 * @since sim_test_support 1.1.0
 */
class FaultPlan
{
  public:
    /** @brief The error of a failure planned without one. */
    static constexpr int kAnyError = -1;

    FaultPlan();
    ~FaultPlan();

    FaultPlan(const FaultPlan &)            = delete;
    FaultPlan &operator=(const FaultPlan &) = delete;

    /**
     * @brief Makes one call fail.
     * @param operation The double's name for it.
     * @param call      Which call, counted from 1 since the plan was made or
     *                  reset. One that has been made already changes nothing.
     * @param error     What next() returns for it: a status or an `errno`
     *                  value, as the double defines.
     */
    void
    failCall(std::string_view operation, size_t call, int error = kAnyError);

    /**
     * @brief Makes a call and every later one fail, as when a device is gone.
     *        A failCall() for one of them goes first.
     * @param operation The double's name for it.
     * @param call      The first call that fails, counted as in failCall().
     * @param error     As in failCall().
     */
    void
    failFrom(std::string_view operation, size_t call, int error = kAnyError);

    /**
     * @brief Counts a call of @p operation. For the double.
     * @return The error to fail with, or nothing if the call succeeds.
     */
    [[nodiscard]] std::optional<int> next(std::string_view operation);

    /** @brief How many calls of @p operation were made. */
    [[nodiscard]] size_t calls(std::string_view operation) const;

    /** @brief Forgets every planned failure and every call. */
    void reset();

  private:
    struct Impl;
    std::unique_ptr<Impl> m_pImpl;
};

} // namespace embr::test_support
