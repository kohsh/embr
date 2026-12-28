/**
 * @file stm32_power.c
 * @brief embrHalSleep() on the STM32s: `CLOCKS` is Stop mode, with the regulator in
 *        low-power mode. The page numbers are those of RM0383 Rev 4.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/power.h"
#include "../irq/sleep_hold.h"
#include "stm32_family.h"
#include "stm32_pin.h"
#include "stm32_power_family.h"
#include "stm32_rtc.h"
#include "stm32_timer.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>
#include <embr/hal/uart.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define LINES 16U

/** 33 us from Stop with the slow regulator (DS10314 table 34), 300 for the PLL (table 41),
 *  and the slow clock's setting up: 6 ticks. */
#define LATENCY_US 700U
/** Out of Standby to the program: the reset and the start of its clocks. */
#define OFF_LATENCY_US  5000U
#define MODER_ALTERNATE 2U
/** From arming the RTC to WFI it takes microseconds; 2 ms on the fastest LSI. */
#define OFF_LEAST_TICKS 100U
/** A crystal takes 2 ms, and that is only typical (table 37). */
#define CRYSTAL_US 3300U
/** Less than this on top isn't worth the way down and back. */
#define WORTH_US 1000U

/** No more in one piece, however fast the LSI: a wake-up in 20 s costs nothing. */
#define MOST_US 20000000U

/** After a measurement, in per mille; it drifts until the next one. */
#define LSI_ERROR_PERMILLE 10U

#define MAX_LOOPS 10000000U

/* ==== Internal Types ====================================================== */

/** @brief What arming the pins has changed. */
typedef struct armedPins
{
    uint32_t lines;      /**< Those that were off before. */
    uint32_t oldEnabled; /**< Bit n: line n's interrupt was on. */
} armedPins_t;

/* ==== Forward Declarations ================================================ */

static bool
s_pinCanWake(const embrHalWakePin_t *pPin, embrHalSleepLevel_t level);
static bool s_limits(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);
static uint64_t s_mostUs(embrHalSleepLevel_t level);
static bool     s_prepare(const embrHalSleepConfig_t *pCfg);
static bool     s_isPinActive(const embrHalWakePin_t *pPin);
static void     s_stopCore(void);
static uint64_t
s_stopClocks(const embrHalSleepConfig_t *pCfg, uint64_t us, bool *pTimeUp);
static uint64_t s_nextTimerUs(void);
static void     s_kick(void);
static bool     s_turnOff(const embrHalSleepConfig_t *pCfg, uint64_t us);
static bool
s_lastWake(const embrHalSleepConfig_t *pCfg, embrHalSleepResult_t *pResult);
static bool        s_preparePin(const embrHalWakePin_t *pPin);
static armedPins_t s_armPins(const embrHalSleepConfig_t *pCfg);
static void        s_disarmPins(armedPins_t armed);
static bool        s_isAnyActive(const embrHalSleepConfig_t *pCfg);
static void        s_restoreClocks(uint32_t control, uint32_t config);
static void
s_waitFor(volatile const uint32_t *pReg, uint32_t mask, uint32_t value);
static IRQn_Type s_irqOfLine(uint32_t line);
static void      s_awaitLastBits(void);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalPowerPort_t embrHalChipPowerPort = {
    .pIrq        = &embrHalChipIrqPort,
    .pinCanWake  = s_pinCanWake,
    .limits      = s_limits,
    .mostUs      = s_mostUs,
    .prepare     = s_prepare,
    .isPinActive = s_isPinActive,
    .stopCore    = s_stopCore,
    .stopClocks  = s_stopClocks,
    .nextTimerUs = s_nextTimerUs,
    .kick        = s_kick,
    .turnOff     = s_turnOff,
    .lastWake    = s_lastWake,
};

/* ==== Static Function Implementations: The Port =========================== */

static bool
s_pinCanWake
(
    const embrHalWakePin_t *pPin,
    embrHalSleepLevel_t     level
)
{
    uint16_t mask = 0U;
    return embrHalStm32PinOpen(pPin->pin, &mask) != NULL &&
           (level != EMBR_HAL_SLEEP_OFF ||
            embrHalStm32WakeupPin(pPin->pin, pPin->bHigh) != 0U);
}

static bool
s_limits
(
    embrHalSleepLevel_t   level,
    embrHalSleepLimits_t *pLimits
)
{
    if (level == EMBR_HAL_SLEEP_CORE)
    {
        *pLimits = (embrHalSleepLimits_t){.latencyUs = 1U};
        return true;
    }
    if (level == EMBR_HAL_SLEEP_OFF)
    {
        *pLimits = (embrHalSleepLimits_t){
            .latencyUs          = OFF_LATENCY_US,
            .clockErrorPermille = LSI_ERROR_PERMILLE,
        };
        return true;
    }
    const bool     bCrystal  = (RCC->CR & RCC_CR_HSEON) != 0U;
    const uint32_t latencyUs = LATENCY_US + (bCrystal ? CRYSTAL_US : 0U);
    *pLimits                 = (embrHalSleepLimits_t){
        .leastUs   = latencyUs + WORTH_US,
        .latencyUs = latencyUs,
        .clockErrorPermille =
            embrHalStm32RtcIsOnLsi() ? LSI_ERROR_PERMILLE : 1U,
    };
    return true;
}

static uint64_t
s_mostUs
(
    embrHalSleepLevel_t level
)
{
    const uint64_t most =
        (level == EMBR_HAL_SLEEP_CLOCKS) ? MOST_US : UINT64_MAX;
    if (!embrHalSleepWatchdogOn ||
        (level == EMBR_HAL_SLEEP_CLOCKS && !embrHalStm32WatchdogRunsInStop()))
    {
        return most;
    }
    const uint32_t measured = embrHalStm32RtcHz();
    const uint32_t hz       = (measured != 0U && embrHalStm32RtcIsOnLsi())
                                  ? measured
                                  : EMBR_HAL_STM32_LSI_MAX_HZ;
    const uint64_t ticks =
        ((uint64_t)IWDG->RLR + 1U) * (4UL << (IWDG->PR & 0x7U));
    // An eighth is left for the way back and what the program does before it sleeps.
    const uint64_t watchdog = ((ticks * 1000000U) / hz) * 7U / 8U;
    return watchdog < most ? watchdog : most;
}

static bool
s_prepare
(
    const embrHalSleepConfig_t *pCfg
)
{
    uint32_t lines = 0U;
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        const uint32_t line = 1UL << embrHalPinNumber(pCfg->pPins[i].pin);
        if ((lines & line) != 0U || !s_preparePin(&pCfg->pPins[i]))
        {
            return false; // One line has one port
        }
        lines |= line;
    }
    embrHalSleepResult_t last = {0};
    (void)s_lastWake(
        NULL, &last
    ); // Before this sleep clears what it is told by
    if (pCfg->deepest == EMBR_HAL_SLEEP_CORE)
    {
        return true;
    }
    // Off, nobody cuts a long time into pieces.
    return embrHalStm32RtcStart() &&
           (pCfg->deepest != EMBR_HAL_SLEEP_OFF ||
            ((uint64_t)pCfg->wakeAfterMs * embrHalStm32RtcHz()) / 1000U <=
                (uint64_t)EMBR_HAL_STM32_RTC_MAX_SECONDS *
                    EMBR_HAL_STM32_RTC_SECOND);
}

static bool
s_isPinActive
(
    const embrHalWakePin_t *pPin
)
{
    uint16_t            mask  = 0U;
    const GPIO_TypeDef *pPort = embrHalStm32PinOpen(pPin->pin, &mask);
    return ((pPort->IDR & mask) != 0U) == pPin->bHigh;
}

static void
s_stopCore
(
    void
)
{
    __DSB();
    __WFI();
}

static uint64_t
s_stopClocks
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us,
    bool                       *pTimeUp
)
{
    const uint32_t hz      = embrHalStm32RtcHz();
    const uint32_t control = RCC->CR;
    const uint32_t config  = RCC->CFGR;

    s_awaitLastBits();
    embrHalStm32TickPause();
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->pause();
    }
    const uint32_t    start = embrHalStm32RtcTicks();
    const armedPins_t armed = s_armPins(pCfg);
    // The edges are looked for from here on; a level from before has none.
    if (embrHalStm32RtcArm((us * hz) / 1000000U) && !s_isAnyActive(pCfg) &&
        s_nextTimerUs() != 0U)
    {
        __DSB();
        embrHalStm32Stop();
        s_restoreClocks(control, config);
    }
    *pTimeUp = embrHalStm32RtcDisarm();
    s_disarmPins(armed);

    const uint32_t ticks =
        embrHalStm32RtcTicksBetween(start, embrHalStm32RtcTicks());
    const uint64_t tookUs = ((uint64_t)ticks * 1000000U) / hz;
    if (embrHalSleepClock != NULL)
    {
        embrHalSleepClock->resume(tookUs);
    }
    embrHalStm32TickResume(tookUs);
    return tookUs;
}

static uint64_t
s_nextTimerUs
(
    void
)
{
    return embrHalSleepClock != NULL ? embrHalSleepClock->nextTimerUs()
                                     : UINT64_MAX;
}

static void
s_kick
(
    void
)
{
    IWDG->KR = 0xAAAAU; // Does nothing unless it runs
}

/** @brief Standby. All that is left are the RTC, its registers and the wake-up pins. */
static bool
s_turnOff
(
    const embrHalSleepConfig_t *pCfg,
    uint64_t                    us
)
{
    (void)
        embrHalSystemResetCause(); // Or the next start takes an old flag for its cause
    s_awaitLastBits();             // Takes long: before the time runs
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        const embrHalWakePin_t *pPin = &pCfg->pPins[i];
        embrHalStm32ArmWakeupPin(
            embrHalStm32WakeupPin(pPin->pin, pPin->bHigh), pPin
        );
    }
    bool bArmed = true;
    if (us != EMBR_HAL_POWER_NO_TIME)
    {
        const uint64_t ticks = (us * embrHalStm32RtcHz()) / 1000000U;
        bArmed               = embrHalStm32RtcArm(
            ticks > OFF_LEAST_TICKS ? ticks : OFF_LEAST_TICKS
        );
    }
    // Only edges wake it. One that came before the flags were cleared is lost with them, but
    // its level is still there. One that comes later pends the pin's interrupt as well, with
    // which WFI does nothing: what Standby does with a flag that is set, no manual says.
    const armedPins_t armed = s_armPins(pCfg);
    embrHalStm32ForgetWakeups();
    if (bArmed && !s_isAnyActive(pCfg) && !embrHalStm32RtcIsOver())
    {
        embrHalStm32Standby();
    }

    // Still here: an interrupt is pending, or a pin was faster. As if nothing had been.
    s_disarmPins(armed);
    embrHalStm32DisarmWakeupPins();
    (void)embrHalStm32RtcDisarm();
    return bArmed;
}

static bool
s_lastWake
(
    const embrHalSleepConfig_t *pCfg,
    embrHalSleepResult_t       *pResult
)
{
    static bool     s_bAsked = false;
    static bool     s_bTime  = false;
    static uint32_t s_pins   = 0U;
    if (embrHalSystemResetCause() != EMBR_HAL_RESET_WAKE)
    {
        return false;
    }
    if (!s_bAsked)
    {
        // The next sleep clears it all. The RTC would go on, too.
        embrHalStm32BackupUnlock();
        s_bTime  = embrHalStm32RtcDisarm();
        s_pins   = embrHalStm32WokenByPins(s_bTime);
        s_bAsked = true;
    }
    pResult->wokenBy = (s_bTime ? EMBR_HAL_WAKE_TIME : 0U) |
                       (s_pins != 0U ? EMBR_HAL_WAKE_PIN : 0U);
    for (uint8_t i = 0U; pCfg != NULL && i < pCfg->pinCount; ++i)
    {
        const embrHalWakePin_t *pPin = &pCfg->pPins[i];
        const uint32_t number = embrHalStm32WakeupPin(pPin->pin, pPin->bHigh);
        if (number != 0U && (s_pins & (1UL << (number - 1U))) != 0U)
        {
            pResult->pins |= 1UL << i;
        }
    }
    return true;
}

/* ==== Static Function Implementations: Pins =============================== */

/** @brief An input with its pull. False if its line is in use for something else. */
static bool
s_preparePin
(
    const embrHalWakePin_t *pPin
)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    const uint32_t number = embrHalPinNumber(pPin->pin);
    const uint32_t line   = 1UL << number;
    if ((EMBR_HAL_STM32_EXTI_MASK & line) != 0U)
    {
        // The program has an interrupt there. That will do, if it is this pin's and comes
        // with the level that wakes.
        const uint32_t port =
            (SYSCFG->EXTICR[number / 4U] >> ((number % 4U) * 4U)) & 0xFU;
        const uint32_t edges = pPin->bHigh ? EMBR_HAL_STM32_EXTI_RISING
                                           : EMBR_HAL_STM32_EXTI_FALLING;
        return port == embrHalPinPort(pPin->pin) && (edges & line) != 0U;
    }
    uint16_t      mask  = 0U;
    GPIO_TypeDef *pPort = embrHalStm32PinOpen(pPin->pin, &mask);
    if (((pPort->MODER >> (number * 2U)) & 0x3U) == MODER_ALTERNATE)
    {
        return true; // A peripheral's: its level can be read, and wakes, all the same
    }
    GPIO_InitTypeDef init = {
        .Pin  = mask,
        .Mode = GPIO_MODE_INPUT,
        .Pull = GPIO_NOPULL,
    };
    if (pPin->pull == EMBR_HAL_GPIO_PULL_UP)
    {
        init.Pull = GPIO_PULLUP;
    }
    else if (pPin->pull == EMBR_HAL_GPIO_PULL_DOWN)
    {
        init.Pull = GPIO_PULLDOWN;
    }
    HAL_GPIO_Init(pPort, &init);
    return true;
}

static armedPins_t
s_armPins
(
    const embrHalSleepConfig_t *pCfg
)
{
    armedPins_t armed = {0};
    for (uint32_t line = 0U; line < LINES; ++line)
    {
        armed.oldEnabled |=
            (NVIC_GetEnableIRQ(s_irqOfLine(line)) != 0U) ? 1UL << line : 0U;
    }
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        const embrHalWakePin_t *pPin   = &pCfg->pPins[i];
        const uint32_t          number = embrHalPinNumber(pPin->pin);
        const uint32_t          line   = 1UL << number;
        if ((EMBR_HAL_STM32_EXTI_MASK & line) != 0U)
        {
            continue; // The program's own
        }
        const uint32_t shift = (number % 4U) * 4U;
        MODIFY_REG(
            SYSCFG->EXTICR[number / 4U], 0xFUL << shift,
            (uint32_t)embrHalPinPort(pPin->pin) << shift
        );
        MODIFY_REG(EMBR_HAL_STM32_EXTI_RISING, line, pPin->bHigh ? line : 0U);
        MODIFY_REG(EMBR_HAL_STM32_EXTI_FALLING, line, pPin->bHigh ? 0U : line);
        EMBR_HAL_STM32_EXTI_PENDING = line;
        SET_BIT(EMBR_HAL_STM32_EXTI_MASK, line);
        HAL_NVIC_EnableIRQ(s_irqOfLine(number));
        armed.lines |= line;
    }
    return armed;
}

/** @brief Leaves nothing pending of what the program has no handler for. */
static void
s_disarmPins
(
    armedPins_t armed
)
{
    for (uint32_t number = 0U; number < LINES; ++number)
    {
        const uint32_t line = 1UL << number;
        if ((armed.lines & line) == 0U)
        {
            continue;
        }
        CLEAR_BIT(EMBR_HAL_STM32_EXTI_MASK, line);
        CLEAR_BIT(EMBR_HAL_STM32_EXTI_RISING, line);
        CLEAR_BIT(EMBR_HAL_STM32_EXTI_FALLING, line);
        EMBR_HAL_STM32_EXTI_PENDING = line;
        if ((armed.oldEnabled & line) == 0U)
        {
            HAL_NVIC_DisableIRQ(s_irqOfLine(number));
            HAL_NVIC_ClearPendingIRQ(s_irqOfLine(number));
        }
        // Else the handler is there, and finds nothing if it was only this line.
    }
}

static bool
s_isAnyActive
(
    const embrHalSleepConfig_t *pCfg
)
{
    for (uint8_t i = 0U; i < pCfg->pinCount; ++i)
    {
        if (s_isPinActive(&pCfg->pPins[i]))
        {
            return true;
        }
    }
    return false;
}

/* ==== Static Function Implementations: Clocks ============================= */

/**
 * @brief After Stop mode the chip runs on the HSI; the crystal and the PLL are off, but
 *        their settings are still there (p. 80, 93). By hand, as ST's calls count on a tick.
 */
static void
s_restoreClocks
(
    uint32_t control,
    uint32_t config
)
{
    if ((RCC->CFGR & RCC_CFGR_SWS) == (config & RCC_CFGR_SWS))
    {
        return; // It ran on the HSI, or an interrupt was pending and it never stopped
    }
    if ((control & RCC_CR_HSEON) != 0U)
    {
        SET_BIT(RCC->CR, RCC_CR_HSEON);
        s_waitFor(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY);
    }
    if ((control & RCC_CR_PLLON) != 0U)
    {
        SET_BIT(RCC->CR, RCC_CR_PLLON);
        s_waitFor(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY);
    }
    embrHalStm32SelectClock(config);
    s_waitFor(&RCC->CFGR, RCC_CFGR_SWS, config & RCC_CFGR_SWS);
}

/** @brief A chip that can't get its clocks back starts from the beginning. */
static void
s_waitFor
(
    volatile const uint32_t *pReg,
    uint32_t                 mask,
    uint32_t                 value
)
{
    for (uint32_t i = 0U; i < MAX_LOOPS; ++i)
    {
        if ((*pReg & mask) == value)
        {
            return;
        }
    }
    NVIC_SystemReset();
}

/** @brief Until the UARTs have sent what the program has written: it returns before that. */
static void
s_awaitLastBits
(
    void
)
{
    static const struct
    {
        uint8_t            id;
        USART_TypeDef     *pUart;
        volatile uint32_t *pClockEnable;
        uint32_t           clockMask;
        IRQn_Type          irqn;
    } kUarts[] = {EMBR_HAL_STM32_UARTS};
    for (uint32_t i = 0U; i < sizeof kUarts / sizeof kUarts[0]; ++i)
    {
        if ((*kUarts[i].pClockEnable & kUarts[i].clockMask) != 0U &&
            (kUarts[i].pUart->CR1 & (USART_CR1_UE | USART_CR1_TE)) ==
                (USART_CR1_UE | USART_CR1_TE))
        {
            uint32_t loops = MAX_LOOPS;
            while ((embrHalStm32UartStatus(kUarts[i].pUart) &
                    EMBR_HAL_STM32_UART_SENT) == 0U &&
                   --loops != 0U)
            {
            }
        }
    }
}

static IRQn_Type
s_irqOfLine
(
    uint32_t line
)
{
    if (line <= 4U)
    {
        return (IRQn_Type)((uint32_t)EXTI0_IRQn + line);
    }
    return line <= 9U ? EXTI9_5_IRQn : EXTI15_10_IRQn;
}
