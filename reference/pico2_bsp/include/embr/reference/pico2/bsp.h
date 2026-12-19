/**
 * @file bsp.h
 * @ingroup embr_reference_pico2_board
 * @brief The Raspberry Pi Pico 2 reference board's support package for Embr
 *        Boot's RP2350 port (clocks, GP22 button, USB; no panel).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/rp2350/bsp.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief Returns the reference board BSP for the active RP2350 ISA. */
const embrBootBsp_t *embrRefPico2Bsp(void);

#ifdef __cplusplus
}
#endif
