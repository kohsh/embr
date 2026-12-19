/**
 * @file flash.h
 * @ingroup embr_lite_stm32g4
 * @brief 64-bit double-word programming and dual-bank 2 KB page erase on the
 *        STM32G4's flash, the erase in the background. The caller decides
 *        which addresses and pages it may touch.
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

/** @brief The state of a background erase. @since lite_stm32g4 1.0.0 */
typedef enum embrLiteG4EraseState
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
 * @brief Programs one 8-byte aligned 64-bit double-word (strict ECC: target
 *        double-word must be erased `0xFFFFFFFFFFFFFFFF`); false if
 *        @p address isn't 8-byte aligned or on a flash error.
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteFlashProgramDoubleWord(uint32_t address, uint64_t value);

/**
 * @brief Starts erasing the 2 KB page the flash controller numbers
 *        @p pageNumber (`0..127` Bank 1, `128..255` Bank 2 via `BKER`), and
 *        returns at once.
 * @since lite_stm32g4 1.0.0
 */
void embrLiteFlashEraseStart(uint32_t pageNumber);

/** @brief Whether the erase finished. @since lite_stm32g4 1.0.0 */
embrLiteEraseState_t embrLiteFlashErasePoll(void);

#ifdef __cplusplus
}
#endif
