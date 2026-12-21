/**
 * @file bsp.h
 * @ingroup embr_reference_blackpill_board
 * @brief The STM32F411CE reference board's support package for Embr Boot's
 *        STM32F4 port: clocks, the KEY button and USB; no panel
 *        (firmware only).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/stm32f4/bsp.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief The reference board, as the STM32F4 port needs it. */
const embrBootBsp_t *embrRefBlackPillBsp(void);

#ifdef __cplusplus
}
#endif
