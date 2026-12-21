/**
 * @file clock.c
 * @ingroup embr_lite_stm32g4
 * @brief HSE, 170 MHz PLL + Range 1 Boost + HSI48/CRS start-up (RM0440 §7)
 *        and the SysTick millisecond.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32g4/clock.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx.h>

/* ==== Private Macros ====================================================== */

/** @brief The reset clock (HSI16). */
#define CLOCK_RESET_HZ 16000000UL

/** @brief Polls of a ready flag before giving up. */
#define CLOCK_READY_POLLS 2000000UL

/* ==== Private Variables =================================================== */

static volatile uint32_t s_ms           = 0U;
static bool              s_bInterrupted = false;

/* ==== Interrupt Handlers ================================================== */

void SysTick_Handler(void);

void
SysTick_Handler
(
    void
)
{
    s_ms = s_ms + 1U;
}

/* ==== Private Function Implementations ==================================== */

/** @brief Waits for @p mask in @p *pReg to read @p want; false on time-out. */
static bool
clockWait
(
    const volatile uint32_t *pReg,
    uint32_t                 mask,
    uint32_t                 want
)
{
    for (uint32_t i = 0U; i < CLOCK_READY_POLLS; ++i)
    {
        if ((*pReg & mask) == want)
        {
            return true;
        }
    }
    return false;
}

/** @brief The PPRE field for an APB divider of @p div. */
static uint32_t
clockApbBits
(
    uint8_t div
)
{
    uint32_t bits = 0U; /* not divided */
    for (uint8_t d = 2U; d <= div; d = (uint8_t)(d * 2U))
    {
        bits = (bits == 0U) ? 4U : (bits + 1U);
    }
    return bits;
}

/** @brief Encodes PLLR divider (2, 4, 6, 8 -> 0..3). */
static uint32_t
clockPllRBits
(
    uint8_t pllR
)
{
    switch (pllR)
    {
        case 2U: return 0U;
        case 4U: return 1U;
        case 6U: return 2U;
        case 8U: return 3U;
        default: return 0U;
    }
}

/* ==== Public Function Implementations ===================================== */

void
embrLiteClockStartAtReset
(
    void
)
{
    SysTick->LOAD  = (CLOCK_RESET_HZ / 1000U) - 1U;
    SysTick->VAL   = 0U;
    SysTick->CTRL  = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    s_bInterrupted = false;
}

bool
embrLiteClockInit
(
    const embrLiteClock_t *pClock
)
{
    SysTick->CTRL = 0U;

    RCC->APB1ENR1 |= RCC_APB1ENR1_PWREN;
    (void)RCC->APB1ENR1;

    /* Select Range 1 (and Boost if requested for > 150 MHz). */
    PWR->CR1 = (PWR->CR1 & ~PWR_CR1_VOS_Msk) | PWR_CR1_VOS_0;
    if (!clockWait(&PWR->SR2, PWR_SR2_VOSF, 0U))
    {
        return false;
    }
    if (pClock->bRange1Boost)
    {
        PWR->CR5 &= ~PWR_CR5_R1MODE;
    }
    else
    {
        PWR->CR5 |= PWR_CR5_R1MODE;
    }

    RCC->CR |= RCC_CR_HSEON;
    if (!clockWait(&RCC->CR, RCC_CR_HSERDY, RCC_CR_HSERDY))
    {
        return false;
    }

    FLASH->ACR = (uint32_t)pClock->flashLatency | FLASH_ACR_PRFTEN |
                 FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    if (!clockWait(
            &FLASH->ACR, FLASH_ACR_LATENCY, (uint32_t)pClock->flashLatency
        ))
    {
        return false;
    }

    RCC->PLLCFGR = RCC_PLLCFGR_PLLSRC_HSE |
                   (((uint32_t)pClock->pllM - 1U) << RCC_PLLCFGR_PLLM_Pos) |
                   ((uint32_t)pClock->pllN << RCC_PLLCFGR_PLLN_Pos) |
                   (clockPllRBits(pClock->pllR) << RCC_PLLCFGR_PLLR_Pos) |
                   RCC_PLLCFGR_PLLREN;

    RCC->CR |= RCC_CR_PLLON;
    if (!clockWait(&RCC->CR, RCC_CR_PLLRDY, RCC_CR_PLLRDY))
    {
        return false;
    }

    RCC->CFGR =
        (RCC->CFGR &
         ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2 | RCC_CFGR_SW)) |
        (clockApbBits(pClock->apb1Div) << RCC_CFGR_PPRE1_Pos) |
        (clockApbBits(pClock->apb2Div) << RCC_CFGR_PPRE2_Pos) | RCC_CFGR_SW_PLL;
    if (!clockWait(&RCC->CFGR, RCC_CFGR_SWS, RCC_CFGR_SWS_PLL))
    {
        return false;
    }

    if (pClock->bUseHsi48Usb)
    {
        RCC->CRRCR |= RCC_CRRCR_HSI48ON;
        if (!clockWait(&RCC->CRRCR, RCC_CRRCR_HSI48RDY, RCC_CRRCR_HSI48RDY))
        {
            return false;
        }
        RCC->CCIPR    &= ~RCC_CCIPR_CLK48SEL; /* 00: HSI48 */
        RCC->APB1ENR1 |= RCC_APB1ENR1_CRSEN;
        (void)RCC->APB1ENR1;
        CRS->CR |= CRS_CR_AUTOTRIMEN | CRS_CR_CEN;
    }

    s_ms           = 0U;
    s_bInterrupted = true;
    SysTick->LOAD  = (pClock->sysclkHz / 1000U) - 1U;
    SysTick->VAL   = 0U;
    NVIC_SetPriority(SysTick_IRQn, (1UL << __NVIC_PRIO_BITS) - 1UL);
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_TICKINT_Msk |
                    SysTick_CTRL_ENABLE_Msk;
    return true;
}

uint32_t
embrLiteClockNowMs
(
    void
)
{
    if (!s_bInterrupted && ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) != 0U))
    {
        s_ms = s_ms + 1U;
    }
    return s_ms;
}

void
embrLiteClockDelayMs
(
    uint32_t ms
)
{
    const uint32_t start = embrLiteClockNowMs();
    while ((uint32_t)(embrLiteClockNowMs() - start) < ms)
    {
    }
}

void
embrLiteClockStop
(
    void
)
{
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
}
