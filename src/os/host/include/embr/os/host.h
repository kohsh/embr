/**
 * @file host.h
 * @brief What only the host's kernel has: a clock that a test moves, and interrupts that it
 *        plays.
 * @addtogroup embr_os
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Stops the real clock: from now on time only passes with embrOsHostClockAdvance().
 *        The time starts at 0.
 * @since os_host 1.0.0
 */
void embrOsHostClockTakeOver(void);

/** @brief Moves the clock on; every wait that is over ends. @since os_host 1.0.0 */
void embrOsHostClockAdvance(uint32_t ms);

/** @brief Goes back to the real clock. @since os_host 1.0.0 */
void embrOsHostClockGiveBack(void);

/** @brief How many threads wait for the kernel right now, to move the clock when all do. @since os_host 1.0.0 */
uint32_t embrOsHostWaiting(void);

/**
 * @brief Whether the kernel runs, as embrOsContext() has it. It does unless a test says that
 *        it doesn't, to try what a program does before.
 * @since os_host 1.0.0
 */
void embrOsHostSetRunning(bool bRunning);

/**
 * @brief Calls @p fn, as an interrupt, each time a thread is about to wait: the place to end
 *        what it waits for, without a second thread. NULL for none.
 * @since os_host 1.0.0
 */
void embrOsHostOnWait(void (*fn)(void *pCtx), void *pCtx);

/** @brief This thread plays an interrupt until embrOsHostInterruptEnd(). Nests. @since os_host 1.0.0 */
void embrOsHostInterruptBegin(void);

/** @brief The other end of embrOsHostInterruptBegin(). @since os_host 1.0.0 */
void embrOsHostInterruptEnd(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os */
