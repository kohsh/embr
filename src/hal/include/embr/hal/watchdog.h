/**
 * @file watchdog.h
 * @brief The watchdog: resets the chip unless the program keeps saying that it is
 *        alive.
 *
 * It runs on a clock of its own and can't be stopped again on every chip, so there
 * is no call to stop it. The STM32's clock for it is only good to about a third:
 * leave room.
 *
 * With Embr Boot the bootloader has started it already, and `embr::boot_app` feeds
 * it.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/status.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Public Function Declarations ======================================== */

/** @brief The longest time embrHalWatchdogStart() takes, in ms. @since hal 3.0.0 */
uint32_t embrHalWatchdogMaxMs(void);

/**
 * @brief Starts the watchdog, or changes its time. The chip resets when
 *        embrHalWatchdogKick() isn't called for @p timeoutMs; never sooner, by the
 *        watchdog's own clock.
 * @return #EMBR_HAL_INVALID for 0, or more than embrHalWatchdogMaxMs().
 * @since hal 3.0.0
 */
embrHalStatus_t embrHalWatchdogStart(uint32_t timeoutMs);

/** @brief Starts the time over. Also from interrupts. @since hal 3.0.0 */
void embrHalWatchdogKick(void);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
