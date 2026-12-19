/**
 * @file board.h
 * @ingroup embr_board_stm32g474ce_weact
 * @brief The bare WeAct STM32G474CE core board: its crystal and clock tree.
 *
 * @defgroup embr_board_stm32g474ce_weact Board: WeAct STM32G474CE (C11 firmware)
 * @brief The bare board a product builds on: the start-up file and linker
 *        script (through stm32-cmake), the Cortex-M fault handlers, newlib's
 *        system calls and heap, and the clock tree for its 8 MHz crystal.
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
 * @since board_stm32g474ce_weact 1.0.0
 */
#define EMBR_BOARD_WEACT_G474_HSE_HZ 8000000UL

/**
 * @brief SYSCLK with embrBoardWeActG474Clock, in Hz.
 * @since board_stm32g474ce_weact 1.0.0
 */
#define EMBR_BOARD_WEACT_G474_SYSCLK_HZ 170000000UL

/* ==== Public Variables ==================================================== */

/**
 * @brief 8 MHz HSE -> PLL -> 170 MHz SYSCLK (Range 1 Boost, 4 WS), with
 *        HSI48 + CRS for 48 MHz USB, for embrHalSystemClockInit().
 * @since board_stm32g474ce_weact 1.0.0
 */
extern const embrHalClockConfig_t embrBoardWeActG474Clock;

/**
 * @brief Called by the HardFault, MemManage, BusFault and UsageFault handlers
 *        with the fault status (`SCB->CFSR`). If it returns, the handler
 *        stops the core.
 * @since board_stm32g474ce_weact 1.0.0
 */
typedef void (*embrBoardWeActG474FaultHook_t)(uint32_t faultStatus);

/**
 * @brief Sets the fault hook (NULL for none): a product records the fault
 *        or resets, an Embr Boot app through embrBootAppFaultReset().
 * @since board_stm32g474ce_weact 1.0.0
 */
void embrBoardWeActG474SetFaultHook(embrBoardWeActG474FaultHook_t hook);

#ifdef __cplusplus
}
#endif

/** @} */
