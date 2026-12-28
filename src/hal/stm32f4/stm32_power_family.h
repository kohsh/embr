/**
 * @file stm32_power_family.h
 * @brief What sleeping (`stm32_power.c`, `stm32_rtc.c`) needs to know about the STM32F4.
 *        The page numbers are those of RM0383 Rev 4.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/pin.h>
#include <embr/hal/power.h>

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

/** @brief The backup registers, but for the last, which is Embr Boot's. */
#define EMBR_HAL_STM32_BACKUP_FIRST RTC->BKP0R
#define EMBR_HAL_STM32_BACKUP_COUNT 19U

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

/** @brief The number of the wake-up pin that @p pin is, from 1; 0: none, or not at that level. */
static inline uint32_t
embrHalStm32WakeupPin(
    embrHalPin_t pin,
    bool         bHigh
)
{
    return (embrHalPinPort(pin) == 0U && embrHalPinNumber(pin) == 0U && bHigh)
               ? 1U
               : 0U; // PA0 is the only one, and only rising (p. 77)
}

/** @brief Lets wake-up pin @p number end Standby. It has a pull-down by itself then. */
static inline void
embrHalStm32ArmWakeupPin(
    uint32_t                number,
    const embrHalWakePin_t *pPin
)
{
    (void)number;
    (void)pPin;
    SET_BIT(PWR->CSR, PWR_CSR_EWUP);
}

/** @brief As before embrHalStm32ArmWakeupPin(). */
static inline void
embrHalStm32DisarmWakeupPins(
    void
)
{
    CLEAR_BIT(PWR->CSR, PWR_CSR_EWUP);
}

/** @brief Clears the wake-up flag, with which there is no Standby. */
static inline void
embrHalStm32ForgetWakeups(
    void
)
{
    SET_BIT(PWR->CR, PWR_CR_CWUF);
    // It takes two cycles (p. 88): the reads are longer
    (void)READ_REG(PWR->CR);
    (void)READ_REG(PWR->CSR);
}

/** @brief Standby. Returns at once if an interrupt is pending or a wake-up on record. */
static inline void
embrHalStm32Standby(
    void
)
{
    SET_BIT(PWR->CR, PWR_CR_PDDS);
    SET_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    __DSB();
    __WFI();
    CLEAR_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    CLEAR_BIT(PWR->CR, PWR_CR_PDDS); // Or the next Stop is a Standby
}

/**
 * @brief Whether a pin or the time ended a Standby; only true once. The flag of the Standby is
 *        there, too, when the reset pin or the watchdog did (table 19).
 * @param bNoReset No flag of a reset is set: a bootloader has taken them, and that of the
 *                 Standby. Then it has left the wake-up's only if that was it.
 */
static inline bool
embrHalStm32TakeStandbyWake(
    bool bNoReset
)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    const uint32_t flags = PWR->CSR;
    SET_BIT(PWR->CR, PWR_CR_CSBF);
    return (flags & PWR_CSR_WUF) != 0U &&
           ((flags & PWR_CSR_SBF) != 0U || bNoReset);
}

/** @brief Bit n - 1: wake-up pin n was it. Here the flag also stands for the RTC. */
static inline uint32_t
embrHalStm32WokenByPins(
    bool bByTime
)
{
    return ((PWR->CSR & PWR_CSR_WUF) != 0U && !bByTime) ? 1U : 0U;
}
