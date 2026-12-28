/**
 * @file stm32_rtc.h
 * @brief The clock that goes on while the others stand still: the RTC, counting its own
 *        ticks, and its wake-up timer.
 */

#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief The most ticks that the wake-up timer takes to within a few of them. */
#define EMBR_HAL_STM32_RTC_MAX_TICKS (0x10000U * 16U)
/** @brief The most that it takes at all, in seconds of the calendar: later by up to one. */
#define EMBR_HAL_STM32_RTC_MAX_SECONDS 0x20000U
/** @brief What the calendar takes for a second. With the LSE it is one. */
#define EMBR_HAL_STM32_RTC_SECOND 32768U

/* ==== Function Prototypes ================================================= */

/**
 * @brief Lets the RTC run and measures its clock against the CPU's, which takes about 10 ms:
 *        the first time, and when the last time is long ago. Not with the lock held.
 *
 * It runs on the LSI, unless the program has given it the LSE.
 * @return False if it doesn't run, or runs on the HSE, which stops as well.
 */
bool embrHalStm32RtcStart(void);

/** @brief The clock's rate as measured, in Hz; 0 before embrHalStm32RtcStart(). */
uint32_t embrHalStm32RtcHz(void);

/** @brief Whether the RTC runs on the LSI, as the independent watchdog does. */
bool embrHalStm32RtcIsOnLsi(void);

/** @brief The time in ticks. Starts over every day. */
uint32_t embrHalStm32RtcTicks(void);

/** @brief The ticks from @p start to @p end, which are less than a day apart. */
uint32_t embrHalStm32RtcTicksBetween(uint32_t start, uint32_t end);

/**
 * @brief Lock held: pends the RTC's interrupt in @p ticks, or up to 15 sooner. More than
 *        #EMBR_HAL_STM32_RTC_MAX_TICKS are rounded up to seconds.
 */
bool embrHalStm32RtcArm(uint64_t ticks);

/** @brief Lock held: no more interrupt. True if the time was over. */
bool embrHalStm32RtcDisarm(void);
