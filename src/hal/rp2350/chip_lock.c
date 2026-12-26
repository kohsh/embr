/**
 * @file chip_lock.c
 * @brief The lock against interrupts and the other core: a hardware spin lock.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"

/* ==== Library Includes ==================================================== */
#include <hardware/sync.h>
#include <pico/platform.h>

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalIrqPort_t embrHalChipIrqPort = {
    .lock   = embrHalChipLock,
    .unlock = embrHalChipUnlock,
    .core   = embrHalChipCore,
};

/* ==== Function Implementations ============================================ */

uint32_t
embrHalChipLock
(
    void
)
{
    // One of those the SDK leaves to applications that know who else uses it.
    return spin_lock_blocking(spin_lock_instance(PICO_SPINLOCK_ID_OS2));
}

void
embrHalChipUnlock
(
    uint32_t state
)
{
    spin_unlock(spin_lock_instance(PICO_SPINLOCK_ID_OS2), state);
}

uint32_t
embrHalChipCore
(
    void
)
{
    return get_core_num();
}
