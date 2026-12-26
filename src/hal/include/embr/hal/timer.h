/**
 * @file timer.h
 * @brief A microsecond clock, and timers that call back.
 *
 * One hardware timer of the chip drives any number of embrHalTimer_t. A program
 * starts it once, with embrHalClockStart(), before anything else here.
 *
 * Callbacks run in an interrupt: keep them short. They may use every function here,
 * also on their own timer, and whatever else says that it may be called from an
 * interrupt.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief The shortest period: a shorter one would leave no time for the program. @since hal 3.0.0 */
#define EMBR_HAL_TIMER_MIN_PERIOD_US (50U)

/* ==== Types =============================================================== */

/** @brief Called from the interrupt when a timer is due. @since hal 3.0.0 */
typedef void (*embrHalTimerFn_t)(void *pCtx);

/** @brief The hardware behind the clock. @since hal 3.0.0 */
typedef struct embrHalClockSource
{
    /**
     * On STM32, a timer with 32 bits that nothing else uses: 2 or 5. The other
     * chips have one for this and ignore it.
     */
    uint8_t unit;
    /** The interrupt's priority, 0 (most urgent) to 15. */
    uint32_t irqPrio;
} embrHalClockSource_t;

/**
 * @brief One timer. The caller owns it and leaves its fields alone; it must stay
 *        in place while it runs.
 * @since hal 3.0.0
 */
typedef struct embrHalTimer
{
    embrHalTimerFn_t     callback;
    void                *pCtx;
    struct embrHalTimer *pNext;
    uint64_t             dueUs;
    uint32_t             periodUs;
    bool                 bQueued;
} embrHalTimer_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts the clock at 0. After embrHalSystemClockInit().
 * @return False if the chip can't run it from that timer.
 * @since hal 3.0.0
 */
bool embrHalClockStart(const embrHalClockSource_t *pSource);

/** @brief Microseconds since embrHalClockStart(). Never goes back, from any context. @since hal 3.0.0 */
uint64_t embrHalClockUs(void);

/** @brief Waits at least @p us microseconds, polling. @since hal 3.0.0 */
void embrHalClockDelayUs(uint32_t us);

/** @brief Readies @p pTimer, stopped. @since hal 3.0.0 */
void
embrHalTimerInit(embrHalTimer_t *pTimer, embrHalTimerFn_t callback, void *pCtx);

/**
 * @brief Calls back once, @p delayUs from now or as soon after as interrupts
 *        allow. Starts a running timer over.
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalTimerStartOnce(embrHalTimer_t *pTimer, uint32_t delayUs);

/**
 * @brief Calls back every @p periodUs, the first time after one period. The
 *        times don't drift; one that is missed altogether is left out.
 * @return #EMBR_HAL_INVALID below #EMBR_HAL_TIMER_MIN_PERIOD_US.
 * @since hal 3.0.0
 */
embrHalStatus_t
embrHalTimerStartPeriodic(embrHalTimer_t *pTimer, uint32_t periodUs);

/**
 * @brief Stops the timer. When this returns, its callback isn't running and won't
 *        again: if it is running on the other core, this waits for its end. Called
 *        from the callback itself, or from an interrupt that interrupted it, it
 *        doesn't wait.
 * @since hal 3.0.0
 */
void embrHalTimerStop(embrHalTimer_t *pTimer);

/** @brief True while a callback is still to come. @since hal 3.0.0 */
bool embrHalTimerIsRunning(const embrHalTimer_t *pTimer);

/** @brief On STM32, for the vector table: the clock timer's interrupt. @since hal 3.0.0 */
void embrHalClockIrqHandler(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
