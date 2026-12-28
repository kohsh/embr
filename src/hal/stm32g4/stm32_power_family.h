/**
 * @file stm32_power_family.h
 * @brief What sleeping (`stm32_power.c`, `stm32_rtc.c`) needs to know about the STM32G4.
 *        The page numbers are those of RM0440 Rev 9.
 */

#pragma once

/* ==== Application Includes ================================================ */
#include "stm32_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/pin.h>
#include <embr/hal/power.h>
#include <embr/hal/stm32/pin.h>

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

/** @brief The backup registers, but for the last, which is Embr Boot's. */
#define EMBR_HAL_STM32_BACKUP_FIRST TAMP->BKP0R
#define EMBR_HAL_STM32_BACKUP_COUNT 31U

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

/** @brief The number of the wake-up pin that @p pin is, from 1; 0: none. */
static inline uint32_t
embrHalStm32WakeupPin(
    embrHalPin_t pin,
    bool         bHigh
)
{
    (void)bHigh; // Either level will do
    static const embrHalPin_t kPins[] = {
        EMBR_HAL_STM32_PIN(A, 0), EMBR_HAL_STM32_PIN(C, 13),
        EMBR_HAL_STM32_PIN(E, 6), EMBR_HAL_STM32_PIN(A, 2),
        EMBR_HAL_STM32_PIN(C, 5),
    }; // DS12288, table 12
    for (uint32_t i = 0U; i < sizeof kPins / sizeof kPins[0]; ++i)
    {
        if (embrHalPinPort(kPins[i]) == embrHalPinPort(pin) &&
            embrHalPinNumber(kPins[i]) == embrHalPinNumber(pin))
        {
            return i + 1U;
        }
    }
    return 0U;
}

/** @brief Lets wake-up pin @p number end Standby, with its pull, which PWR takes over. */
static inline void
embrHalStm32ArmWakeupPin(
    uint32_t                number,
    const embrHalWakePin_t *pPin
)
{
    // PUCRA, PDCRA, PUCRB, PDCRB, ...: two registers a port (p. 289)
    volatile uint32_t *pPulls = &PWR->PUCRA + (2U * embrHalPinPort(pPin->pin));
    const uint32_t     bit    = 1UL << embrHalPinNumber(pPin->pin);
    CLEAR_BIT(pPulls[0], bit);
    CLEAR_BIT(pPulls[1], bit);
    if (pPin->pull == EMBR_HAL_GPIO_PULL_UP)
    {
        SET_BIT(pPulls[0], bit);
    }
    else if (pPin->pull == EMBR_HAL_GPIO_PULL_DOWN)
    {
        SET_BIT(pPulls[1], bit);
    }
    SET_BIT(PWR->CR3, PWR_CR3_APC);
    MODIFY_REG(
        PWR->CR4, PWR_CR4_WP1 << (number - 1U),
        pPin->bHigh ? 0U : PWR_CR4_WP1 << (number - 1U)
    );
    SET_BIT(PWR->CR3, PWR_CR3_EWUP1 << (number - 1U));
}

/** @brief As before embrHalStm32ArmWakeupPin(). */
static inline void
embrHalStm32DisarmWakeupPins(
    void
)
{
    CLEAR_BIT(
        PWR->CR3, PWR_CR3_APC | PWR_CR3_EWUP1 | PWR_CR3_EWUP2 | PWR_CR3_EWUP3 |
                      PWR_CR3_EWUP4 | PWR_CR3_EWUP5
    );
}

/** @brief Clears the wake-up flags, with which there is no Standby. */
static inline void
embrHalStm32ForgetWakeups(
    void
)
{
    PWR->SCR = PWR_SCR_CWUF;
    (void)READ_REG(PWR->SR1);
}

/** @brief Standby. Returns at once if an interrupt is pending or a wake-up on record. */
static inline void
embrHalStm32Standby(
    void
)
{
    SET_BIT(PWR->CR3, PWR_CR3_EIWF); // For the RTC
    MODIFY_REG(PWR->CR1, PWR_CR1_LPMS, PWR_CR1_LPMS_STANDBY);
    SET_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    __DSB();
    __WFI();
    CLEAR_BIT(SCB->SCR, SCB_SCR_SLEEPDEEP_Msk);
    CLEAR_BIT(PWR->CR1, PWR_CR1_LPMS);
}

/**
 * @brief Whether a pin or the time ended a Standby; only true once. The flag of the Standby is
 *        there, too, when the reset pin or the watchdog did (table 47).
 * @param bNoReset No flag of a reset is set: a bootloader has taken them, and that of the
 *                 Standby. Then it has left the wake-up's only if that was it.
 */
static inline bool
embrHalStm32TakeStandbyWake(
    bool bNoReset
)
{
    __HAL_RCC_PWR_CLK_ENABLE();
    const uint32_t flags = PWR->SR1;
    PWR->SCR             = PWR_SCR_CSBF;
    return (flags & (PWR_SR1_WUF | PWR_SR1_WUFI)) != 0U &&
           ((flags & PWR_SR1_SBF) != 0U || bNoReset);
}

/** @brief Bit n - 1: wake-up pin n was it. */
static inline uint32_t
embrHalStm32WokenByPins(
    bool bByTime
)
{
    (void)bByTime;
    return PWR->SR1 & PWR_SR1_WUF;
}
