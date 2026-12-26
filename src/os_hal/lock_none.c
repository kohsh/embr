/**
 * @file lock_none.c
 * @ingroup embr_hal
 * @brief The HAL objects' lock without an OS: a flag, for programs that run code
 *        on two cores. Whoever waits polls it. Interrupts never take it, so they
 *        may stay on.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/hal/lock.h>
#include <embr/hal/system.h>

/* ==== Forward Declarations ================================================ */

static volatile uint32_t *s_flag(embrHalLock_t *pLock);

/* ==== Function Implementations ============================================ */

void
embrHalLockInit
(
    embrHalLock_t *pLock
)
{
    embrHalAtomicStoreU32Rel(s_flag(pLock), 0U);
}

bool
embrHalLockTake
(
    embrHalLock_t *pLock,
    uint32_t       timeoutMs
)
{
    const uint32_t start = embrHalSystemGetTickMs();
    while (embrHalAtomicExchangeU32(s_flag(pLock), 1U) != 0U)
    {
        if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
            (embrHalSystemGetTickMs() - start) >= timeoutMs)
        {
            return false;
        }
    }
    return true;
}

void
embrHalLockGive
(
    embrHalLock_t *pLock
)
{
    embrHalAtomicStoreU32Rel(s_flag(pLock), 0U);
}

/* ==== Static Function Implementations ===================================== */

static volatile uint32_t *
s_flag
(
    embrHalLock_t *pLock
)
{
    return (volatile uint32_t *)(void *)pLock->storage;
}
