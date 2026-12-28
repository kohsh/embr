/**
 * @file stm32_rtc.c
 * @brief The RTC as a slow clock. The page numbers are those of RM0383 Rev 4;
 *        the STM32G4's RTC does the same, with some registers elsewhere.
 */

/* ==== Application Includes ================================================ */
#include "stm32_rtc.h"

#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include "stm32_power_family.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/system.h>

/* ==== Constants =========================================================== */

#define SECOND_TICKS EMBR_HAL_STM32_RTC_SECOND
#define DAY_TICKS    (86400U * SECOND_TICKS)
/** The first prescaler divides by 1, so that the sub-seconds count every tick (p. 432). */
#define PRESCALERS (SECOND_TICKS - 1U)

#define MEASURE_TICKS                                                          \
    256U /**< 5 to 15 ms; an edge is found within some cycles. */
#define MEASURE_AGAIN                                                          \
    300000U /**< In ms: the LSI drifts with the temperature. */
#define MAX_LOOPS   1000000U
#define WAKEUP_PRIO 0U

/* ==== Static Variables ==================================================== */

static uint32_t s_hz         = 0U;
static uint32_t s_measuredMs = 0U;

/* ==== Forward Declarations ================================================ */

static bool     s_startClock(void);
static bool     s_setPrescalers(void);
static bool     s_measure(void);
static bool     s_waitForEdge(uint32_t *pTicks, uint32_t *pCycles);
static bool     s_waitFor(volatile const uint32_t *pReg, uint32_t mask);
static void     s_unlock(void);
static void     s_lock(void);
static uint32_t s_fromBcd(uint32_t bcd);

/* ==== Function Implementations ============================================ */

bool
embrHalStm32RtcStart
(
    void
)
{
    if (s_hz != 0U && (embrHalSystemGetTickMs() - s_measuredMs) < MEASURE_AGAIN)
    {
        return true;
    }
    return s_startClock() && s_setPrescalers() && s_measure();
}

uint32_t
embrHalStm32RtcHz
(
    void
)
{
    return s_hz;
}

bool
embrHalStm32RtcIsOnLsi
(
    void
)
{
    return (RCC->BDCR & RCC_BDCR_RTCSEL) == RCC_BDCR_RTCSEL_1;
}

uint32_t
embrHalStm32RtcTicks
(
    void
)
{
    // Straight from the counters, which may change between two reads or during one: only
    // two rounds that agree are right (p. 437).
    uint32_t time = RTC->TR;
    uint32_t sub  = RTC->SSR;
    for (;;)
    {
        const uint32_t timeAgain = RTC->TR;
        const uint32_t subAgain  = RTC->SSR;
        if (timeAgain == time && subAgain == sub)
        {
            break;
        }
        time = timeAgain;
        sub  = subAgain;
    }
    const uint32_t seconds = (s_fromBcd((time >> 16U) & 0x3FU) * 3600U) +
                             (s_fromBcd((time >> 8U) & 0x7FU) * 60U) +
                             s_fromBcd(time & 0x7FU);
    return (seconds * SECOND_TICKS) + (SECOND_TICKS - 1U - (sub & 0x7FFFU));
}

uint32_t
embrHalStm32RtcTicksBetween
(
    uint32_t start,
    uint32_t end
)
{
    return end >= start ? end - start : (DAY_TICKS - start) + end;
}

bool
embrHalStm32RtcArm
(
    uint64_t ticks
)
{
    // It counts every second tick, or, for longer, every sixteenth, or seconds (p. 451).
    uint32_t select = RTC_CR_WUCKSEL_0 | RTC_CR_WUCKSEL_1;
    uint64_t counts = ticks / 2U; // Rather early than late
    if (counts > 0x10000U)
    {
        select = 0U;
        counts = ticks / 16U;
    }
    if (counts > 0x10000U)
    {
        select = RTC_CR_WUCKSEL_2;
        counts = (ticks + SECOND_TICKS - 1U) / SECOND_TICKS;
        counts = counts < EMBR_HAL_STM32_RTC_MAX_SECONDS
                     ? counts
                     : EMBR_HAL_STM32_RTC_MAX_SECONDS;
        if (counts > 0x10000U)
        {
            select |= RTC_CR_WUCKSEL_1; // It adds 0x10000 by itself
            counts -= 0x10000U;
        }
    }

    s_unlock();
    CLEAR_BIT(RTC->CR, RTC_CR_WUTE);
    const bool bReady =
        s_waitFor(&EMBR_HAL_STM32_RTC_STATE, EMBR_HAL_STM32_RTC_WUTWF);
    if (bReady)
    {
        RTC->WUTR = (counts == 0U) ? 0U : (uint32_t)counts - 1U;
        MODIFY_REG(RTC->CR, RTC_CR_WUCKSEL, select);
        embrHalStm32RtcForget();
        SET_BIT(RTC->CR, RTC_CR_WUTIE | RTC_CR_WUTE);
    }
    s_lock();

    SET_BIT(EMBR_HAL_STM32_EXTI_RISING, EMBR_HAL_STM32_RTC_LINE);
    EMBR_HAL_STM32_EXTI_PENDING = EMBR_HAL_STM32_RTC_LINE;
    SET_BIT(EMBR_HAL_STM32_EXTI_MASK, EMBR_HAL_STM32_RTC_LINE);
    HAL_NVIC_ClearPendingIRQ(RTC_WKUP_IRQn);
    HAL_NVIC_SetPriority(RTC_WKUP_IRQn, WAKEUP_PRIO, 0U);
    HAL_NVIC_EnableIRQ(RTC_WKUP_IRQn);
    return bReady;
}

bool
embrHalStm32RtcDisarm
(
    void
)
{
    const bool bOver = embrHalStm32RtcIsOver();
    s_unlock();
    CLEAR_BIT(RTC->CR, RTC_CR_WUTIE | RTC_CR_WUTE);
    embrHalStm32RtcForget();
    s_lock();
    // The program has no handler for it: nothing of it may be left.
    CLEAR_BIT(EMBR_HAL_STM32_EXTI_MASK, EMBR_HAL_STM32_RTC_LINE);
    EMBR_HAL_STM32_EXTI_PENDING = EMBR_HAL_STM32_RTC_LINE;
    HAL_NVIC_DisableIRQ(RTC_WKUP_IRQn);
    HAL_NVIC_ClearPendingIRQ(RTC_WKUP_IRQn);
    return bOver;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_startClock
(
    void
)
{
    embrHalStm32BackupUnlock();

    uint32_t source = RCC->BDCR & RCC_BDCR_RTCSEL;
    if (source == RCC_BDCR_RTCSEL)
    {
        return false; // The HSE. Only a reset of the whole domain could change that
    }
    if (source != RCC_BDCR_RTCSEL_0) // Not the LSE
    {
        // Without LSION but with LSIRDY, a watchdog keeps it on: that of a bootloader.
        if ((RCC->CSR & (RCC_CSR_LSION | RCC_CSR_LSIRDY)) == RCC_CSR_LSIRDY)
        {
            embrHalSleepWatchdogOn = true;
        }
        SET_BIT(RCC->CSR, RCC_CSR_LSION);
        if (!s_waitFor(&RCC->CSR, RCC_CSR_LSIRDY))
        {
            return false;
        }
        MODIFY_REG(RCC->BDCR, RCC_BDCR_RTCSEL, RCC_BDCR_RTCSEL_1);
    }
    SET_BIT(RCC->BDCR, RCC_BDCR_RTCEN);
    return true;
}

static bool
s_setPrescalers
(
    void
)
{
    s_unlock();
    SET_BIT(
        RTC->CR, RTC_CR_BYPSHAD
    ); // The shadows are old after a sleep (p. 437)
    bool bDone = true;
    if (RTC->PRER != PRESCALERS)
    {
        SET_BIT(EMBR_HAL_STM32_RTC_STATE, EMBR_HAL_STM32_RTC_INIT);
        bDone = s_waitFor(&EMBR_HAL_STM32_RTC_STATE, EMBR_HAL_STM32_RTC_INITF);
        if (bDone)
        {
            RTC->PRER = PRESCALERS; // Two writes, one for each (p. 435)
            RTC->PRER = PRESCALERS;
        }
        CLEAR_BIT(EMBR_HAL_STM32_RTC_STATE, EMBR_HAL_STM32_RTC_INIT);
    }
    s_lock();
    return bDone;
}

/** @brief Counts the CPU's cycles between two of the slow clock's edges. */
static bool
s_measure
(
    void
)
{
    SET_BIT(CoreDebug->DEMCR, CoreDebug_DEMCR_TRCENA_Msk);
    SET_BIT(DWT->CTRL, DWT_CTRL_CYCCNTENA_Msk);

    uint32_t startTicks  = 0U;
    uint32_t startCycles = 0U;
    uint32_t endTicks    = 0U;
    uint32_t endCycles   = 0U;
    if (!s_waitForEdge(&startTicks, &startCycles))
    {
        return false;
    }
    while (embrHalStm32RtcTicksBetween(startTicks, embrHalStm32RtcTicks()) <
           MEASURE_TICKS)
    {
    }
    if (!s_waitForEdge(&endTicks, &endCycles))
    {
        return false;
    }
    const uint32_t ticks  = embrHalStm32RtcTicksBetween(startTicks, endTicks);
    const uint32_t cycles = endCycles - startCycles;
    if (cycles == 0U)
    {
        return false;
    }
    s_hz = (uint32_t)((((uint64_t)ticks * SystemCoreClock) + (cycles / 2U)) /
                      cycles);
    s_measuredMs = embrHalSystemGetTickMs();
    return s_hz != 0U;
}

/** @brief The next edge. Without interrupts, or one could come between it and the count. */
static bool
s_waitForEdge
(
    uint32_t *pTicks,
    uint32_t *pCycles
)
{
    const uint32_t state = embrHalChipLock();
    const uint32_t start = embrHalStm32RtcTicks();
    uint32_t       ticks = start;
    for (uint32_t i = 0U; i < MAX_LOOPS && ticks == start; ++i)
    {
        ticks = embrHalStm32RtcTicks();
    }
    *pCycles = DWT->CYCCNT;
    embrHalChipUnlock(state);
    *pTicks = ticks;
    return ticks != start;
}

/** @brief By loops: the tick may stand still. */
static bool
s_waitFor
(
    volatile const uint32_t *pReg,
    uint32_t                 mask
)
{
    for (uint32_t i = 0U; i < MAX_LOOPS; ++i)
    {
        if ((*pReg & mask) != 0U)
        {
            return true;
        }
    }
    return false;
}

static void
s_unlock
(
    void
)
{
    RTC->WPR = 0xCAU;
    RTC->WPR = 0x53U;
}

static void
s_lock
(
    void
)
{
    RTC->WPR = 0xFFU;
}

static uint32_t
s_fromBcd
(
    uint32_t bcd
)
{
    return ((bcd >> 4U) * 10U) + (bcd & 0xFU);
}
