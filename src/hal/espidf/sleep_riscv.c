/**
 * @file sleep_riscv.c
 * @brief Stops the ESP32-P4's core: WFI also ends for an interrupt that is off by MIE.
 */

/* ==== Application Includes ================================================ */
#include "../irq/sleep.h"

/* ==== Library Includes ==================================================== */
#include <esp_cpu.h>
#include <riscv/csr.h>
#include <riscv/encoding.h>

/* ==== Function Implementations ============================================ */

bool
embrHalChipSleepUnless
(
    embrHalSleepIsOverFn_t isOver,
    void                  *pCtx
)
{
    // Not by the interrupt threshold, as FreeRTOS does: what is below that wakes nobody.
    const uint32_t before = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    const bool     bOver  = isOver(pCtx);
    if (!bOver)
    {
        esp_cpu_wait_for_intr();
    }
    RV_SET_CSR(mstatus, before & MSTATUS_MIE);
    return bOver;
}
