/**
 * @file board.h
 * @ingroup embr_board_stm32f411ce_blackpill
 * @brief The bare WeAct STM32F411CE Black Pill: its crystal and clock tree.
 *
 * @defgroup embr_board_stm32f411ce_blackpill Board: STM32F411CE Black Pill (C11 firmware)
 * @brief The bare board a product builds on: the start-up file and linker
 *        script (through stm32-cmake), the Cortex-M fault handlers, newlib's
 *        system calls and heap, and the clock tree for its 25 MHz crystal.
 *        No product pins: the product wires its peripherals itself.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief The board's crystal (HSE), in Hz.
 * @since board_stm32f411ce_blackpill 1.0.0
 */
#define EMBR_BOARD_BLACKPILL_HSE_HZ 25000000UL

/**
 * @brief SYSCLK with embrBoardBlackPillClock, in Hz.
 * @since board_stm32f411ce_blackpill 1.0.0
 */
#define EMBR_BOARD_BLACKPILL_SYSCLK_HZ 96000000UL

/* ==== Public Variables ==================================================== */

/**
 * @brief 25 MHz HSE -> PLL -> 96 MHz SYSCLK, with 48 MHz for APB1 and USB
 *        (PLLQ), for embrHalSystemClockInit().
 * @since board_stm32f411ce_blackpill 1.0.0
 */
extern const embrHalClockConfig_t embrBoardBlackPillClock;

/**
 * @brief Called by the HardFault, MemManage, BusFault and UsageFault handlers
 *        with the fault status (`SCB->CFSR`). If it returns, the handler
 *        stops the core.
 * @since board_stm32f411ce_blackpill 1.2.0
 */
typedef void (*embrBoardBlackPillFaultHook_t)(uint32_t faultStatus);

/**
 * @brief Sets the fault hook (NULL for none): a product records the fault
 *        or resets, an Embr Boot app through embrBootAppFaultReset().
 * @since board_stm32f411ce_blackpill 1.2.0
 */
void embrBoardBlackPillSetFaultHook(embrBoardBlackPillFaultHook_t hook);

#ifdef __cplusplus
}
#endif

/** @} */
