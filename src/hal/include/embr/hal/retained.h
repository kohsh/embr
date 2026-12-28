/**
 * @file retained.h
 * @brief A few bytes that are still there after the chip was off (#EMBR_HAL_SLEEP_OFF), and
 *        after every reset but the loss of power.
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief How many bytes embrHalRetainedSave() takes at most: 24 on every chip, or more. @since hal 3.2.0 */
size_t embrHalRetainedSize(void);

/**
 * @brief Keeps a copy of @p pData, instead of what was kept before. From the program only.
 *
 * A reset in the middle leaves nothing: embrHalRetainedLoad() then says false.
 *
 * @return False if @p bytes is 0 or more than embrHalRetainedSize().
 * @since hal 3.2.0
 */
bool embrHalRetainedSave(const void *pData, size_t bytes);

/**
 * @brief Gives back what embrHalRetainedSave() has kept.
 * @param pData Only written if all is well.
 * @param bytes As many as were saved: a program with another layout gets nothing.
 * @return False after a loss of power, and if a bit has changed.
 * @since hal 3.2.0
 */
bool embrHalRetainedLoad(void *pData, size_t bytes);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
