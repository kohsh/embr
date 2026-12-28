/**
 * @file stm32_retained.c
 * @brief `embr/hal/retained.h` on the STM32s: the backup registers, which only the loss of
 *        power clears.
 */

/* ==== Application Includes ================================================ */
#include "../irq/retained.h"
#include "stm32_family.h"
#include "stm32_power_family.h"

/* ==== Forward Declarations ================================================ */

static uint32_t s_read(uint32_t index);
static void     s_write(uint32_t index, uint32_t value);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalRetainedPort_t embrHalChipRetainedPort = {
    .count = EMBR_HAL_STM32_BACKUP_COUNT,
    .read  = s_read,
    .write = s_write,
};

/* ==== Static Function Implementations ===================================== */

static uint32_t
s_read
(
    uint32_t index
)
{
    embrHalStm32BackupUnlock(); // Its bus clock, for one
    return (&EMBR_HAL_STM32_BACKUP_FIRST)[index];
}

static void
s_write
(
    uint32_t index,
    uint32_t value
)
{
    embrHalStm32BackupUnlock();
    (&EMBR_HAL_STM32_BACKUP_FIRST)[index] = value;
}
