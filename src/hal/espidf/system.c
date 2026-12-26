/**
 * @file system.c
 * @ingroup embr_hal_espidf
 * @brief ESP-IDF system init, clock check, tick, delay, and halt.
 *
 * @defgroup embr_hal_espidf HAL Backend: ESP-IDF (C11 firmware)
 * @brief ESP-IDF v5.4 implementation of @ref embr_hal on the ESP32-P4
 *        (RISC-V) and ESP32-S3 (Xtensa).
 * @{
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/system.h>

/* ==== System Includes ===================================================== */
#include <esp_cpu.h>
#include <esp_private/esp_clk.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Helpers (timebase.c) ======================================= */

extern bool     embrEspIdfTimebaseStart(void);
extern uint32_t embrEspIdfTimebaseGetTickMs(void);

/* ==== Public Function Implementations ===================================== */

bool
embrHalSystemInit
(
    void
)
{
    /* ESP-IDF's start-up code has already set up caches, clocks and
     * interrupts before app_main(). */
    return embrEspIdfTimebaseStart();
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
    /* The CPU clock is fixed by sdkconfig (CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ):
     * only the backend default or the running frequency is accepted. */
    return (pCfg->sysClkHz == 0U) ||
           (pCfg->sysClkHz == (uint32_t)esp_clk_cpu_freq());
}

uint32_t
embrHalSystemGetTickMs
(
    void
)
{
    return embrEspIdfTimebaseGetTickMs();
}

void
embrHalSystemDelayMs
(
    uint32_t ms
)
{
    // The clock the tick runs on. esp_rom_delay_us() counts CPU cycles, and
    // drifts from it when the CPU's frequency isn't what it was at start-up.
    const int64_t end = esp_timer_get_time() + ((int64_t)ms * 1000);
    while (esp_timer_get_time() < end)
    {
    }
}

void
embrHalSystemHalt
(
    void
)
{
    portDISABLE_INTERRUPTS();
    for (;;)
    {
        esp_cpu_wait_for_intr();
    }
}

/** @} */ /* end of embr_hal_espidf */
