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
 *        implementations (`embr::hal_backend`, currently STM32F4 via
 *        `EMBR_HAL_BACKEND=stm32f4`).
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
 * @brief Parameterized PLL and bus clock configuration using pure numeric
 *        dividers.
 * @since hal 1.0.0
 */
typedef struct embrHalClockConfig
{
    /** Oscillator input divider M. */
    uint32_t pllM;
    /** PLL VCO multiplier N. */
    uint32_t pllN;
    /** Main SYSCLK divider P (2, 4, 6, or 8). */
    uint32_t pllP;
    /** USB 48 MHz divider Q. */
    uint32_t pllQ;
    /** AHB prescaler (1, 2, 4, ...). */
    uint32_t ahbDiv;
    /** APB1 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb1Div;
    /** APB2 prescaler (1, 2, 4, 8, 16). */
    uint32_t apb2Div;
    /** Flash read latency wait states. */
    uint32_t flashWaitStates;
    /** Core regulator scale (1, 2, or 3). */
    uint32_t voltageScale;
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
