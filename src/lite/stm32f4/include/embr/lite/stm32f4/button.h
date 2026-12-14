/**
 * @file button.h
 * @ingroup embr_lite_stm32f4
 * @brief The board's update button (#embrLiteButton_t).
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32f4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Makes the pin an input, pulled away from its pressed level.
 * @since lite_stm32f4 1.0.0
 */
void embrLiteButtonInit(const embrLiteButton_t *pButton);

/** @brief True while the button is pressed. @since lite_stm32f4 1.0.0 */
bool embrLiteButtonDown(const embrLiteButton_t *pButton);

/**
 * @brief Puts the pin back as reset left it, for the app.
 * @since lite_stm32f4 1.0.0
 */
void embrLiteButtonRelease(const embrLiteButton_t *pButton);

#ifdef __cplusplus
}
#endif
