/**
 * @file sleep_xtensa.c
 * @brief Stops the ESP32-S3's core: WAITI turns interrupts on and stops in one step.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep.h"

/* ==== Library Includes ==================================================== */
#include <esp_cpu.h>
#include <xtensa/config/core.h>
#include <xtensa/xtruntime.h>

/* ==== Function Implementations ============================================ */

bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    const uint32_t before = XTOS_SET_INTLEVEL(XCHAL_EXCM_LEVEL);
    const bool     bOver  = isOver(pCtx);
    if (!bOver)
    {
        esp_cpu_wait_for_intr(); // Returns after the interrupt
    }
    XTOS_RESTORE_INTLEVEL(before);
    return bOver;
}
