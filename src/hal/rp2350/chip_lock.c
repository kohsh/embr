/**
 * @file chip_lock.c
 * @brief The lock against interrupts and the other core: a hardware spin lock.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"

/* ==== Library Includes ==================================================== */
#include <hardware/sync.h>
#include <pico/platform.h>

/* ==== Constants =========================================================== */

/** @brief The last of the 32: spin_lock_claim_unused() starts at 24. Not one that the SDK sets
 *         aside for an OS, as FreeRTOS takes both when it runs on both cores. */
#define CHIP_LOCK 31U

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
    return spin_lock_blocking(spin_lock_instance(CHIP_LOCK));
}

void
embrHalChipUnlock
(
    uint32_t state
)
{
    spin_unlock(spin_lock_instance(CHIP_LOCK), state);
}

uint32_t
embrHalChipCore
(
    void
)
{
    return get_core_num();
}
