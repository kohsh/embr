/**
 * @file stm32_power_family.h
 * @brief What sleeping (`stm32_power.c`, `stm32_rtc.c`) needs to know about the STM32F4.
 *        The page numbers are those of RM0383 Rev 4.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief The LSI at its fastest, in Hz (DS10314 table 40). */
#define EMBR_HAL_STM32_LSI_MAX_HZ 47000U

/** @brief EXTI's line for the RTC's wake-up timer (p. 205). */
#define EMBR_HAL_STM32_RTC_LINE (1UL << 22U)

/** @brief The RTC's state, and in it: set up mode asked for and reached, and whether the
 *         wake-up timer may be written. */
#define EMBR_HAL_STM32_RTC_STATE (RTC->ISR)
#define EMBR_HAL_STM32_RTC_INIT  RTC_ISR_INIT
#define EMBR_HAL_STM32_RTC_INITF RTC_ISR_INITF
#define EMBR_HAL_STM32_RTC_WUTWF RTC_ISR_WUTWF

/** @brief Set in the UART's status once the last bit is out. */
#define EMBR_HAL_STM32_UART_SENT USART_SR_TC

/* ==== Inline Functions ==================================================== */

/** @brief Lets the program write to the RTC and its clock's settings. */
static inline void
embrHalStm32BackupUnlock(
    void
)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    SET_BIT(PWR->CR, PWR_CR_DBP);
    (void)READ_REG(PWR->CR); // It takes until the next read (p. 87)
}

/** @brief Whether the wake-up timer has run out. */
static inline bool
embrHalStm32RtcIsOver(
    void
)
{
    return (RTC->ISR & RTC_ISR_WUTF) != 0U;
}

/** @brief Forgets that. */
static inline void
embrHalStm32RtcForget(
    void
)
{
    RTC->ISR = ~(RTC_ISR_WUTF | RTC_ISR_INIT); // Writing 1 leaves a flag alone
}

/** @brief Whether the independent watchdog goes on in Stop mode: always (p. 80). */
static inline bool
embrHalStm32WatchdogRunsInStop(
    void
)
{
    return true;
}

/** @brief Stop mode, with the regulator in low-power mode, until an interrupt pends. */
static inline void
embrHalStm32Stop(
    void
)
{
    HAL_PWR_EnterSTOPMode(PWR_LOWPOWERREGULATOR_ON, PWR_STOPENTRY_WFI);
}

/** @brief Selects the clock that @p config, an earlier `RCC->CFGR`, had. */
static inline void
embrHalStm32SelectClock(
    uint32_t config
)
{
    MODIFY_REG(RCC->CFGR, RCC_CFGR_SW, config & RCC_CFGR_SW);
}
