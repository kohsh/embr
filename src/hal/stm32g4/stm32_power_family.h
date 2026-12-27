/**
 * @file stm32_power_family.h
 * @brief What sleeping (`stm32_power.c`, `stm32_rtc.c`) needs to know about the STM32G4.
 *        The page numbers are those of RM0440 Rev 9.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

/* ==== Constants =========================================================== */

/** @brief The LSI at its fastest, in Hz (DS12288 table 45). */
#define EMBR_HAL_STM32_LSI_MAX_HZ 34000U

/** @brief EXTI's line for the RTC's wake-up timer (p. 252). */
#define EMBR_HAL_STM32_RTC_LINE (1UL << 20U)

/** @brief The RTC's state, and in it: set up mode asked for and reached, and whether the
 *         wake-up timer may be written. */
#define EMBR_HAL_STM32_RTC_STATE (RTC->ICSR)
#define EMBR_HAL_STM32_RTC_INIT  RTC_ICSR_INIT
#define EMBR_HAL_STM32_RTC_INITF RTC_ICSR_INITF
#define EMBR_HAL_STM32_RTC_WUTWF RTC_ICSR_WUTWF

/** @brief Set in the UART's status once the last bit is out. */
#define EMBR_HAL_STM32_UART_SENT USART_ISR_TC

/* ==== Inline Functions ==================================================== */

/** @brief Lets the program write to the RTC and its clock's settings. */
static inline void
embrHalStm32BackupUnlock(
    void
)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_RCC_RTCAPB_CLK_ENABLE();
    SET_BIT(PWR->CR1, PWR_CR1_DBP);
    (void)READ_REG(PWR->CR1);
}

/** @brief Whether the wake-up timer has run out. */
static inline bool
embrHalStm32RtcIsOver(
    void
)
{
    return (RTC->SR & RTC_SR_WUTF) != 0U;
}

/** @brief Forgets that. */
static inline void
embrHalStm32RtcForget(
    void
)
{
    RTC->SCR = RTC_SCR_CWUTF;
}

/** @brief Whether the independent watchdog goes on in Stop mode: an option byte (p. 112). */
static inline bool
embrHalStm32WatchdogRunsInStop(
    void
)
{
    return (FLASH->OPTR & FLASH_OPTR_IWDG_STOP) != 0U;
}

/** @brief Stop 1, with the low-power regulator, until an interrupt pends. */
static inline void
embrHalStm32Stop(
    void
)
{
    HAL_PWREx_EnterSTOP1Mode(PWR_STOPENTRY_WFI);
}

/**
 * @brief Selects the clock that @p config, an earlier `RCC->CFGR`, had. In boost mode the
 *        AHB has to run at half of it for a microsecond first (p. 233), so always.
 */
static inline void
embrHalStm32SelectClock(
    uint32_t config
)
{
    MODIFY_REG(RCC->CFGR, RCC_CFGR_HPRE, RCC_CFGR_HPRE_DIV2);
    MODIFY_REG(RCC->CFGR, RCC_CFGR_SW, config & RCC_CFGR_SW);
    for (uint32_t i = 0U; i < 200U; ++i)
    {
        __NOP(); // More than a microsecond, at half of 170 MHz
    }
    MODIFY_REG(RCC->CFGR, RCC_CFGR_HPRE, config & RCC_CFGR_HPRE);
}
