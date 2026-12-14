/**
 * @file flash.h
 * @ingroup embr_lite_stm32f4
 * @brief Word programming and sector erase on the STM32F4's flash, the erase
 *        in the background. The caller decides which addresses and sectors
 *        it may touch.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief The state of a background erase. @since lite_stm32f4 1.0.0 */
typedef enum embrLiteEraseState
{
    /** @brief Finished without error. */
    EMBR_LITE_ERASE_DONE = 0,
    /** @brief Still running. */
    EMBR_LITE_ERASE_BUSY = 1,
    /** @brief Finished with a flash error. */
    EMBR_LITE_ERASE_ERROR = 2,
} embrLiteEraseState_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Programs one aligned word (clearing bits only); false if
 *        @p address isn't word aligned or on a flash error.
 * @since lite_stm32f4 1.0.0
 */
bool embrLiteFlashProgramWord(uint32_t address, uint32_t value);

/**
 * @brief Starts erasing the sector the flash controller numbers
 *        @p sectorNumber, and returns at once.
 * @since lite_stm32f4 1.0.0
 */
void embrLiteFlashEraseStart(uint8_t sectorNumber);

/** @brief Whether the erase finished. @since lite_stm32f4 1.0.0 */
embrLiteEraseState_t embrLiteFlashErasePoll(void);

#ifdef __cplusplus
}
#endif
