/**
 * @file lock_host.cpp
 * @ingroup embr_hal
 * @brief The HAL objects' lock on a PC, for tests: a standard mutex in the
 *        object's memory. It is never destroyed, as on a chip.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/lock.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <mutex>
#include <new>

namespace
{

static_assert(sizeof(std::timed_mutex) <= EMBR_HAL_LOCK_STORAGE_SIZE);
static_assert(alignof(std::timed_mutex) <= alignof(embrHalLock_t));

/* ==== Static Function Implementations ===================================== */

std::timed_mutex &
s_mutexOf
(
    embrHalLock_t *pLock
)
{
    return *std::launder(reinterpret_cast<std::timed_mutex *>(pLock->storage));
}

} // namespace

/* ==== Function Implementations ============================================ */

void
embrHalLockInit
(
    embrHalLock_t *pLock
)
{
    new (pLock->storage) std::timed_mutex;
}

bool
embrHalLockTake
(
    embrHalLock_t *pLock,
    uint32_t       timeoutMs
)
{
    if (timeoutMs == EMBR_HAL_WAIT_FOREVER)
    {
        s_mutexOf(pLock).lock();
        return true;
    }
    return s_mutexOf(pLock).try_lock_for(std::chrono::milliseconds(timeoutMs));
}

void
embrHalLockGive
(
    embrHalLock_t *pLock
)
{
    s_mutexOf(pLock).unlock();
}
