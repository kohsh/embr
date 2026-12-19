/**
 * @file system.h
 * @brief Platform-neutral MCU system bootstrap, clock, tick, and halt HAL
 *        interface.
 *
 * Implemented by the active `EMBR_HAL_BACKEND` inside `embr::hal_backend`.
 *
 * @defgroup embr_hal HAL Interface (C11)
 * @brief Target-swappable C11 hardware abstraction interfaces
 *        (`embr::hal`) and factory-dispatched platform
 *        implementations (`embr::hal_backend`).
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Platform-neutral system clock configuration.
 * @since hal 2.0.0
 */
typedef struct embrHalClockConfig
{
    /** Target system clock frequency in Hz (0 = backend default). */
    uint32_t sysClkHz;
    /**
     * Backend-owned clock tree descriptor (e.g. embrHalStm32ClockConfig_t),
     * or NULL for backend defaults.
     */
    const void *pBackendConfig;
} embrHalClockConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Performs base platform MCU initialization (flash prefetch, IRQ
 *        grouping, tick).
 * @since hal 1.0.0
 */
bool embrHalSystemInit(void);

/**
 * @brief Configures system oscillator, PLL, and bus clocks from @p pCfg.
 * @since hal 1.0.0
 */
bool embrHalSystemClockInit(const embrHalClockConfig_t *pCfg);

/**
 * @brief Returns millisecond uptime counter from the hardware tick timer.
 * @since hal 1.0.0
 */
uint32_t embrHalSystemGetTickMs(void);

/**
 * @brief Blocking millisecond delay using the hardware tick timer.
 * @since hal 1.0.0
 */
void embrHalSystemDelayMs(uint32_t ms);

/**
 * @brief Disables interrupts and halts the CPU indefinitely (fatal error path).
 * @since hal 1.0.0
 */
void embrHalSystemHalt(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
