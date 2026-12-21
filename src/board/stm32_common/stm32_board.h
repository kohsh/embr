/**
 * @file stm32_board.h
 * @brief What the STM32 boards' shared sources (src/board/stm32_common) give
 *        each board's own: the fault hook behind its public setter. Private
 *        to the boards; no product includes it.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Types ======================================================== */

/** @brief The fault hook: a board's embrBoard<Board>FaultHook_t. */
typedef void (*embrBoardStm32FaultHook_t)(uint32_t faultStatus);

/* ==== Public Function Declarations ======================================== */

/** @brief Sets the fault hook the fault handlers call (NULL for none). */
void embrBoardStm32SetFaultHook(embrBoardStm32FaultHook_t hook);

#ifdef __cplusplus
}
#endif
