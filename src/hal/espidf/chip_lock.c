/**
 * @file chip_lock.c
 * @brief The lock against interrupts and the other core: ESP-IDF's spin lock.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"

/* ==== System Includes ===================================================== */
#include <esp_cpu.h>
#include <freertos/FreeRTOS.h>

/* ==== Static Variables ==================================================== */

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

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
    portENTER_CRITICAL_SAFE(&s_lock);
    return 0U; // ESP-IDF keeps the interrupt state itself
}

void
embrHalChipUnlock
(
    uint32_t state
)
{
    (void)state;
    portEXIT_CRITICAL_SAFE(&s_lock);
}

uint32_t
embrHalChipCore
(
    void
)
{
    return (uint32_t)esp_cpu_get_core_id();
}
