/**
 * @file stm32_clock.c
 * @brief The microsecond clock on a 32-bit timer: it counts freely, its overflow
 *        makes the upper half, and compare channel 1 is the alarm.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "stm32_timer.h"

/* ==== Constants =========================================================== */

#define CLOCK_HZ 1000000U

/* ==== Static Variables ==================================================== */

static const stm32Timer_t *s_pTimer = NULL;
static uint32_t s_high = 0U; /**< How often the counter came round. */

/* ==== Forward Declarations ================================================ */

static uint64_t s_nowUs(void);
static void     s_setAlarm(uint64_t dueUs);
static void     s_pause(void);
static void     s_resume(uint64_t us);

/* ==== Constants the Shared Code Uses ====================================== */

const embrHalTimerPort_t embrHalChipTimerPort = {
    .irq =
        {
            .lock   = embrHalChipLock,
            .unlock = embrHalChipUnlock,
            .core   = embrHalChipCore,
        },
    .nowUs    = s_nowUs,
    .setAlarm = s_setAlarm,
};

/* ==== Static Constants ==================================================== */

static const embrHalSleepClock_t kSleepClock = {
    .nextTimerUs = embrHalChipTimersNextUs,
    .pause       = s_pause,
    .resume      = s_resume,
};

/* ==== Function Implementations ============================================ */

bool
embrHalClockStart
(
    const embrHalClockSource_t *pSource
)
{
    if (pSource == NULL || (pSource->unit != 2U && pSource->unit != 5U))
    {
        return false; // The others have 16 bits
    }
    const stm32Timer_t *pTimer = embrHalStm32TimerFind(pSource->unit);
    if (pTimer == NULL)
    {
        return false;
    }
    const uint32_t clockHz = embrHalStm32TimerClockHz(pTimer);
    if (clockHz < CLOCK_HZ || (clockHz % CLOCK_HZ) != 0U)
    {
        return false;
    }

    embrHalStm32TimerEnableClock(pTimer);
    TIM_TypeDef *pTim = pTimer->pInstance;
    pTim->CR1         = TIM_CR1_URS; // Only an overflow counts as an update
    pTim->DIER        = 0U;
    pTim->CCMR1       = 0U;
    pTim->CCER        = 0U;
    pTim->PSC         = (clockHz / CLOCK_HZ) - 1U;
    pTim->ARR         = 0xFFFFFFFFU;
    pTim->EGR         = TIM_EGR_UG; // Takes the prescaler over, and starts at 0
    pTim->SR          = 0U;

    s_high     = 0U;
    s_pTimer   = pTimer;
    pTim->DIER = TIM_DIER_UIE | TIM_DIER_CC1IE;
    HAL_NVIC_SetPriority(pTimer->updateIrqn, pSource->irqPrio, 0U);
    HAL_NVIC_EnableIRQ(pTimer->updateIrqn);
    pTim->CR1         |= TIM_CR1_CEN;
    embrHalSleepClock  = &kSleepClock;
    return true;
}

void
embrHalClockIrqHandler
(
    void
)
{
    if (s_pTimer == NULL)
    {
        return;
    }
    TIM_TypeDef   *pTim  = s_pTimer->pInstance;
    const uint32_t state = embrHalChipLock();
    if ((pTim->SR & TIM_SR_UIF) != 0U)
    {
        pTim->SR = ~TIM_SR_UIF; // Writing 1 leaves a flag alone
        ++s_high;
    }
    pTim->SR = ~TIM_SR_CC1IF;
    embrHalChipUnlock(state);
    embrHalChipTimersDue();
}

/* ==== Static Function Implementations ===================================== */

static uint64_t
s_nowUs
(
    void
)
{
    if (s_pTimer == NULL)
    {
        return 0U;
    }
    const TIM_TypeDef *pTim = s_pTimer->pInstance;
    uint32_t           low  = pTim->CNT;
    uint32_t           high = s_high;
    if ((pTim->SR & TIM_SR_UIF) != 0U)
    {
        // It has come round, and the interrupt that counts it is still to come.
        // The counter was read before or after that: read it again, to be after.
        low = pTim->CNT;
        ++high;
    }
    return ((uint64_t)high << 32U) | low;
}

static void
s_setAlarm
(
    uint64_t dueUs
)
{
    if (s_pTimer == NULL)
    {
        return;
    }
    // Only the lower half: with more than an hour to go it comes early, which it may.
    s_pTimer->pInstance->CCR1 = (uint32_t)dueUs;
    if (s_nowUs() >= dueUs)
    {
        // The compare fires when the counter gets there, and it has been.
        NVIC_SetPendingIRQ(s_pTimer->updateIrqn);
    }
}

static void
s_pause
(
    void
)
{
    TIM_TypeDef *pTim = s_pTimer->pInstance;
    CLEAR_BIT(pTim->CR1, TIM_CR1_CEN);
    if ((pTim->SR & TIM_SR_UIF) != 0U)
    {
        pTim->SR = ~TIM_SR_UIF;
        ++s_high;
    }
    // An alarm of a timer that has been stopped would end the sleep for nothing. If one is
    // due, the caller sees it, and s_resume() sets it again.
    pTim->SR = ~TIM_SR_CC1IF;
    NVIC_ClearPendingIRQ(s_pTimer->updateIrqn);
}

static void
s_resume
(
    uint64_t us
)
{
    const uint64_t now  = s_nowUs() + us;
    TIM_TypeDef   *pTim = s_pTimer->pInstance;
    s_high              = (uint32_t)(now >> 32U);
    pTim->CNT           = (uint32_t)now;
    pTim->SR = ~TIM_SR_UIF; // s_nowUs() has counted that round already
    SET_BIT(pTim->CR1, TIM_CR1_CEN);
    embrHalChipTimersRearm();
}
