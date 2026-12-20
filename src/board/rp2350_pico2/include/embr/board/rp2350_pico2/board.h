/**
 * @file board.h
 * @ingroup embr_board_rp2350_pico2
 * @brief The bare Raspberry Pi Pico 2 (RP2350 ARM Cortex-M33 / Hazard3 RISC-V)
 *        board: system clock and fault/trap hook.
 *
 * @defgroup embr_board_rp2350_pico2 Board: Pico 2 RP2350 (C11 firmware)
 * @brief The bare board a product builds on: Pico SDK startup and `PICOBIN`
 *        `IMAGE_DEF` metadata (`ARM-S` vs `RISC-V`), ARM/RISC-V fault/trap
 *        handlers, and the 150 MHz clock descriptor. No product pins: the
 *        product wires its peripherals itself.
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
 * @brief SYSCLK with embrBoardPico2Clock, in Hz.
 * @since board_rp2350_pico2 1.0.0
 */
#define EMBR_BOARD_PICO2_SYSCLK_HZ 150000000UL

/* ==== Types =============================================================== */

/**
 * @brief Called by the ARM HardFault/MemManage/BusFault/UsageFault handlers
 *        (`SCB->CFSR`) or the RISC-V machine exception handler (`mcause`). If
 *        it returns, the handler stops the core.
 * @since board_rp2350_pico2 1.0.0
 */
typedef void (*embrBoardPico2FaultHook_t)(uint32_t faultStatus);

/* ==== Public Variables ==================================================== */

/**
 * @brief Default 150 MHz RP2350 system clock config for
 *        embrHalSystemClockInit().
 * @since board_rp2350_pico2 1.0.0
 */
extern const embrHalClockConfig_t embrBoardPico2Clock;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sets the fault/trap hook (NULL for none): a product records the fault
 *        or resets, an Embr Boot app through embrBootAppFaultReset().
 * @since board_rp2350_pico2 1.0.0
 */
void embrBoardPico2SetFaultHook(embrBoardPico2FaultHook_t hook);

#ifdef __cplusplus
}
#endif

/** @} */
