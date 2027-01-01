/**
 * @file FaultPlan.cpp
 * @brief Which calls of a test double fail, and how.
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/test_support/FaultPlan.h>

/* ==== Standard Library Includes =========================================== */
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace embr::test_support
{

/* ==== Internal Types ====================================================== */

struct FaultPlan::Impl
{
    struct Fault
    {
        size_t call  = 0U;
        int    error = kAnyError;
    };

    struct Operation
    {
        size_t                calls = 0U;
        std::map<size_t, int> single; /**< Error by call. */
        std::optional<Fault>  from;
    };

    /** @brief The operation called @p name, new if need be. Needs the lock. */
    Operation &operation(
        std::string_view name
    )
    {
        const auto it = operations.find(name);
        return it != operations.end()
                   ? it->second
                   : operations.try_emplace(std::string(name)).first->second;
    }

    std::mutex                                    mutex;
    std::map<std::string, Operation, std::less<>> operations;
};

/* ==== Public Methods ====================================================== */

FaultPlan::FaultPlan() : m_pImpl(std::make_unique<Impl>())
{
}

FaultPlan::~FaultPlan() = default;

void
FaultPlan::failCall
(
    std::string_view operation,
    size_t           call,
    int              error
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->operation(operation).single.insert_or_assign(call, error);
}

void
FaultPlan::failFrom
(
    std::string_view operation,
    size_t           call,
    int              error
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->operation(operation).from =
        Impl::Fault{.call = call, .error = error};
}

std::optional<int>
FaultPlan::next
(
    std::string_view operation
)
{
    const std::scoped_lock lock(m_pImpl->mutex);
    Impl::Operation       &state = m_pImpl->operation(operation);
    ++state.calls;
    if (const auto it = state.single.find(state.calls);
        it != state.single.end())
    {
        return it->second;
    }
    if (state.from && state.calls >= state.from->call)
    {
        return state.from->error;
    }
    return std::nullopt;
}

size_t
FaultPlan::calls
(
    std::string_view operation
) const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    const auto             it = m_pImpl->operations.find(operation);
    return it == m_pImpl->operations.end() ? 0U : it->second.calls;
}

void
FaultPlan::reset()
{
    const std::scoped_lock lock(m_pImpl->mutex);
    m_pImpl->operations.clear();
}

} // namespace embr::test_support
