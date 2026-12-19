/**
 * @file bsp.h
 * @ingroup embr_reference_weact_g474_board
 * @brief The WeAct STM32G474CE reference board's support package for Embr
 *        Boot's STM32G4 port: clocks, the PC13 button and USB; no panel
 *        (firmware only).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/stm32g4/bsp.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief The reference board, as the STM32G4 port needs it. */
const embrBootBsp_t *embrRefG4Bsp(void);

#ifdef __cplusplus
}
#endif
