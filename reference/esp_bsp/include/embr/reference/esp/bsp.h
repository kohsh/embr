/**
 * @file bsp.h
 * @ingroup embr_reference_esp_board
 * @brief The ESP reference board's Embr Boot BSP.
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
const embrBootBsp_t *embrRefEspBsp(void);

#ifdef __cplusplus
}
#endif
