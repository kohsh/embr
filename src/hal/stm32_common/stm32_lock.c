/**
 * @file stm32_lock.c
 * @brief The lock against interrupts. These chips have one core.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "stm32_family.h"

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
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

void
embrHalChipUnlock
(
    uint32_t state
)
{
    __set_PRIMASK(state);
}

uint32_t
embrHalChipCore
(
    void
)
{
    return 0U;
}
