/**
 * @file system.c
 * @ingroup embr_hal_rp2350
 * @brief RP2350 system init, 150 MHz PLL clock setup, tick, delay, and halt.
 *
 * @defgroup embr_hal_rp2350 HAL Backend: RP2350 (C11 firmware)
 * @brief Raspberry Pi Pico SDK 2.x implementation of @ref embr_hal on RP2350
 *        (ARM Cortex-M33 Secure and Hazard3 RISC-V).
 * @{
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/system.h>

/* ==== System Includes ===================================================== */
#include <hardware/clocks.h>
#include <hardware/sync.h>
#include <hardware/timer.h>
#include <pico/stdlib.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Helpers (timebase.c) ======================================= */

extern bool     embrRp2350TimebaseStart(void);
extern uint32_t embrRp2350TimebaseGetTickMs(void);

/* ==== Public Function Implementations ===================================== */

bool
embrHalSystemInit
(
    void
)
{
    return embrRp2350TimebaseStart();
}

bool
embrHalSystemClockInit
(
    const embrHalClockConfig_t *pCfg
)
{
    if (pCfg == NULL)
    {
        return false;
    }
    const uint32_t targetHz =
        (pCfg->sysClkHz != 0U) ? pCfg->sysClkHz : 150000000UL;
    if (clock_get_hz(clk_sys) == targetHz)
    {
        return true;
    }
    return set_sys_clock_hz(targetHz, false);
}

uint32_t
embrHalSystemGetTickMs
(
    void
)
{
    return embrRp2350TimebaseGetTickMs();
}

void
embrHalSystemDelayMs
(
    uint32_t ms
)
{
    busy_wait_ms(ms);
}

void
embrHalSystemHalt
(
    void
)
{
    (void)save_and_disable_interrupts();
    for (;;)
    {
        __wfi();
    }
}

/** @} */ /* end of embr_hal_rp2350 */
