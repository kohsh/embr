/**
 * @file bsp.h
 * @ingroup embr_reference_esp32p4_board
 * @brief The ESP32-P4 reference board's Embr Boot BSP.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/espidf/bsp.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief The board's BSP. */
const embrBootBsp_t *embrRefEsp32p4Bsp(void);

#ifdef __cplusplus
}
#endif
