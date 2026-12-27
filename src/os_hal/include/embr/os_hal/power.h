/**
 * @file power.h
 * @brief Sleeping deeper while no task has anything to do.
 *
 * Without it an idle core stops until the next interrupt, which the kernel's tick is, a
 * thousand times a second. With it the tick stops, too, until the next task is due.
 *
 * What it saves in current hasn't been measured on any chip.
 * @addtogroup embr_os_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/power.h>
#include <embr/os/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief What the idle task may do. @since os_hal 2.0.0 */
typedef struct embrOsHalPowerPolicy
{
    /** #EMBR_HAL_SLEEP_CORE or #EMBR_HAL_SLEEP_CLOCKS. Turning the chip off is a decision of the program's. */
    embrHalSleepLevel_t deepest;
    /** If the next task is due sooner, only the core stops, and the tick goes on. */
    uint32_t minIdleMs;
    /**
     * Pins that wake it, or NULL. A pin with an interrupt of its own has to be among them. As
     * long as one has its level, the chip doesn't sleep.
     */
    const embrHalWakePin_t *pPins;
    uint8_t                 pinCount;
    /** The longest wake-up that will do, in microseconds; 0: any. */
    uint32_t maxLatencyUs;
    /**
     * Called after each sleep that a pin has ended, or NULL. In the idle task, so it can't
     * wait: give a signal or a semaphore.
     */
    void (*onPin)(void *pCtx, const embrHalSleepResult_t *pResult);
    void *pCtx;
} embrOsHalPowerPolicy_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief From now on the idle task sleeps as @p pPolicy says. The kernel's time counts it.
 *
 * What needs a clock keeps it, as with embrHalSleep(): a transfer, PWM, an encoder, USB. What
 * the HAL can't know has to say so by embrHalSleepAllowAtMost(), such as a UART that waits
 * for bytes: its clock stops as well.
 *
 * After embrHalClockStart(). On FreeRTOS the config needs `configUSE_TICKLESS_IDLE` 2 and
 * `portSUPPRESS_TICKS_AND_SLEEP()` as in `src/os/freertos/config/FreeRTOSConfig.h`.
 *
 * @param pPolicy Copied; its pins have to stay.
 * @return #EMBR_OS_OK; #EMBR_OS_INVALID if the clock doesn't run or a pin can't wake the chip;
 *         #EMBR_OS_UNSUPPORTED if the kernel is configured without, or the chip hasn't got the level.
 * @since os_hal 2.0.0
 */
embrOsStatus_t embrOsHalPowerStart(const embrOsHalPowerPolicy_t *pPolicy);

/** @brief Back to a core that only stops until the next tick. @since os_hal 2.0.0 */
void embrOsHalPowerStop(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_os_hal */
