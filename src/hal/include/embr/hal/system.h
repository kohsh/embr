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
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

#ifndef __cplusplus
/** @brief Marks a function that doesn't return, in C and C++. @since hal 3.0.0 */
#define EMBR_HAL_NORETURN _Noreturn
#else
#define EMBR_HAL_NORETURN [[noreturn]]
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

/** @brief What reset the chip. @since hal 3.0.0 */
typedef enum embrHalResetCause
{
    /** None of the others, or the chip doesn't say. */
    EMBR_HAL_RESET_UNKNOWN = 0,
    /** Power came on, or dipped. */
    EMBR_HAL_RESET_POWER,
    /** The reset pin. */
    EMBR_HAL_RESET_PIN,
    /** The program, with embrHalSystemReset(). */
    EMBR_HAL_RESET_SOFTWARE,
    /** The watchdog ran out. */
    EMBR_HAL_RESET_WATCHDOG,
    /** It was off (#EMBR_HAL_SLEEP_OFF), and embrHalSleepLastWake() knows why it no longer is. @since hal 3.2.0 */
    EMBR_HAL_RESET_WAKE,
} embrHalResetCause_t;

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

/**
 * @brief Why the program started: what reset the chip. The answer stays the same
 *        until the next reset.
 *
 * After Embr Boot, ask embrBootAppResetCause(): the bootloader has read it first,
 * which clears it on some chips.
 * @since hal 3.0.0
 */
embrHalResetCause_t embrHalSystemResetCause(void);

/** @brief Resets the chip. @since hal 3.0.0 */
EMBR_HAL_NORETURN void embrHalSystemReset(void);

/**
 * @brief Copies up to @p len bytes of the chip's own number to @p pOut: 12 on
 *        STM32, 8 on the RP2350, 6 (its MAC address) on the ESP32s.
 * @return How many it copied.
 * @since hal 3.0.0
 */
size_t embrHalSystemUniqueId(uint8_t *pOut, size_t len);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
