/**
 * @file power_freertos.c
 * @brief FreeRTOS's tickless idle, by embrHalSleep(). The tick stops, one of the HAL's timers
 *        wakes the chip for the next task, and the HAL's clock says how many ticks it was.
 */

/* ==== Application Includes ================================================ */
#include "tick_math.h"

/* ==== Library Includes ==================================================== */
#include <embr/hal/timer.h>
#include <embr/os_hal/power.h>

/* ==== System Includes ===================================================== */
#include <FreeRTOS.h>
#include <task.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>

#if configUSE_TICKLESS_IDLE != 2

/* ==== Function Implementations: Without It ================================ */

embrOsStatus_t
embrOsHalPowerStart
(
    const embrOsHalPowerPolicy_t *pPolicy
)
{
    (void)pPolicy;
    return EMBR_OS_UNSUPPORTED;
}

void
embrOsHalPowerStop
(
    void
)
{
}

#else

/* ==== Constants =========================================================== */

/** The longest sleep at a time, so that no sum gets out of hand. */
#define MOST_MS 60000U

#if !defined(__riscv)
#define SYSTICK_CTRL (*(volatile uint32_t *)0xE000E010U)
#define SYSTICK_LOAD (*(volatile uint32_t *)0xE000E014U)
#define SYSTICK_VAL  (*(volatile uint32_t *)0xE000E018U)
#define ICSR         (*(volatile uint32_t *)0xE000ED04U)
#define TICKINT      (1UL << 1U)
#define PENDSTCLR    (1UL << 25U)
#define PENDSTSET    (1UL << 26U)
#endif

/* ==== Static Variables ==================================================== */

static embrOsHalPowerPolicy_t s_policy;
static volatile bool          s_bOn = false;
static bool                   s_bHasOrigin;
static embrOsHalTickOrigin_t  s_origin;
static embrHalTimer_t         s_timer;

/* ==== Forward Declarations ================================================ */

/** @brief FreeRTOS's idle task calls it by portSUPPRESS_TICKS_AND_SLEEP(). */
void embrOsFreertosSuppressTicks(unsigned long idleTicks);
#if defined(__riscv)
// rp2350_riscv_tick.c
extern bool embrOsFreertosRiscvTickStop(void);
extern void embrOsFreertosRiscvTickResume(void);
extern void embrOsFreertosRiscvTickStart(uint32_t usToNext);
#endif

static bool     s_stopTick(void);
static void     s_resumeTick(void);
static void     s_startTick(uint32_t usToNext);
static uint32_t s_usSinceTick(void);
static bool     s_isOver(void *pCtx);
static void     s_onDue(void *pCtx);

/* ==== Function Implementations ============================================ */

embrOsStatus_t
embrOsHalPowerStart
(
    const embrOsHalPowerPolicy_t *pPolicy
)
{
    if (pPolicy == NULL || pPolicy->deepest == EMBR_HAL_SLEEP_OFF ||
        embrHalClockUs() == 0U)
    {
        return EMBR_OS_INVALID;
    }
    const embrHalSleepConfig_t config = {
        .deepest     = pPolicy->deepest,
        .wakeAfterMs = 1000U,
        .pPins       = pPolicy->pPins,
        .pinCount    = pPolicy->pinCount,
    };
    const embrHalStatus_t status = embrHalSleepCheck(&config);
    if (status != EMBR_HAL_OK)
    {
        return status == EMBR_HAL_UNSUPPORTED ? EMBR_OS_UNSUPPORTED
                                              : EMBR_OS_INVALID;
    }
    embrOsHalPowerStop();
    s_policy     = *pPolicy;
    s_bHasOrigin = false;
    embrHalTimerInit(&s_timer, s_onDue, NULL);
    s_bOn = true;
    return EMBR_OS_OK;
}

void
embrOsHalPowerStop
(
    void
)
{
    s_bOn = false; // The idle task isn't in a sleep while another one runs this
}

void
embrOsFreertosSuppressTicks
(
    unsigned long idleTicks
)
{
    const uint32_t most =
        (uint32_t)(((uint64_t)MOST_MS * configTICK_RATE_HZ) / 1000U);
    const uint32_t ticks = idleTicks < most ? (uint32_t)idleTicks : most;
    if (!s_bOn ||
        ticks < ((uint64_t)s_policy.minIdleMs * configTICK_RATE_HZ) / 1000U)
    {
        return; // The idle hook has stopped the core, and will again
    }
    if (!s_stopTick())
    {
        return; // One is due: the kernel comes first
    }
    if (s_isOver(NULL))
    {
        // A task is ready, or ticks wait to be counted, which would be counted again below.
        s_resumeTick();
        return;
    }

    // The scheduler is suspended here, and the tick stands still: the count doesn't change.
    const uint32_t now = (uint32_t)xTaskGetTickCount();
    if (!s_bHasOrigin)
    {
        s_origin = (embrOsHalTickOrigin_t){
            .us   = embrHalClockUs() - s_usSinceTick(),
            .tick = now,
            .hz   = configTICK_RATE_HZ,
        };
        s_bHasOrigin = true;
    }
    const uint64_t passed = (uint64_t)(uint32_t)(now - s_origin.tick);
    const uint64_t dueUs  = embrOsHalTickUs(&s_origin, passed + ticks);
    const uint64_t nowUs  = embrHalClockUs();

    embrHalSleepResult_t result = {0};
    if (dueUs > nowUs)
    {
        const uint32_t us = (uint32_t)(dueUs - nowUs);
        (void)embrHalTimerStartOnce(&s_timer, us);
        const embrHalSleepConfig_t config = {
            .deepest      = s_policy.deepest,
            .wakeAfterMs  = (us / 1000U) + 2U, // The timer comes first
            .pPins        = s_policy.pPins,
            .pinCount     = s_policy.pinCount,
            .maxLatencyUs = s_policy.maxLatencyUs,
            .isOver       = s_isOver,
        };
        (void)embrHalSleep(&config, &result);
        embrHalTimerStop(&s_timer);
    }

    // By the clock that has counted the sleep, from the origin: no remainder is ever lost.
    const uint64_t backUs = embrHalClockUs();
    const uint64_t due    = embrOsHalTicksAt(&s_origin, backUs);
    uint64_t       step   = due > passed ? due - passed : 0U;
    if (step > ticks)
    {
        step =
            ticks; // Later than meant: the rest is made up for by the ticks to come
    }
    if (step != 0U)
    {
        vTaskStepTick((TickType_t)step);
    }
    const uint64_t nextUs = embrOsHalTickUs(&s_origin, passed + step + 1U);
    s_startTick(nextUs > backUs ? (uint32_t)(nextUs - backUs) : 0U);

    if (result.pins != 0U && s_policy.onPin != NULL)
    {
        s_policy.onPin(s_policy.pCtx, &result);
    }
    // Every so often a new origin: the count may only be a day or so away from it.
    if (passed > (uint64_t)configTICK_RATE_HZ * 3600U)
    {
        s_origin.us    = embrOsHalTickUs(&s_origin, passed);
        s_origin.tick += (uint32_t)passed;
    }
}

/* ==== Static Function Implementations ===================================== */

/** @brief Asked with interrupts off: whether a task has become ready meanwhile. */
static bool
s_isOver
(
    void *pCtx
)
{
    (void)pCtx;
    return eTaskConfirmSleepModeStatus() == eAbortSleep;
}

static void
s_onDue
(
    void *pCtx
)
{
    (void)pCtx; // Its interrupt has done all there is to do
}

/* ==== Static Function Implementations: The Tick =========================== */

#if defined(__riscv)

static bool
s_stopTick
(
    void
)
{
    return embrOsFreertosRiscvTickStop();
}

static void
s_resumeTick
(
    void
)
{
    embrOsFreertosRiscvTickResume();
}

static void
s_startTick
(
    uint32_t usToNext
)
{
    embrOsFreertosRiscvTickStart(usToNext);
}

static uint32_t
s_usSinceTick
(
    void
)
{
    return 0U; // As if one had just been: less than a tick late, once
}

#else

/** @brief No more tick interrupts. False if one is waiting already. */
static bool
s_stopTick
(
    void
)
{
    SYSTICK_CTRL &= ~TICKINT;
    __asm volatile("dsb");
    if ((ICSR & PENDSTSET) != 0U)
    {
        SYSTICK_CTRL |= TICKINT;
        return false;
    }
    return true;
}

/** @brief As if nothing had been. */
static void
s_resumeTick
(
    void
)
{
    SYSTICK_CTRL |= TICKINT;
}

/** @brief Lets it count from anew, so that the next one comes after @p usToNext. */
static void
s_startTick
(
    uint32_t usToNext
)
{
    const uint32_t period = SYSTICK_LOAD;
    const uint64_t counts =
        ((uint64_t)usToNext * (period + 1U) * configTICK_RATE_HZ) / 1000000U;
    SYSTICK_LOAD =
        counts == 0U ? 1U : (counts > period ? period : (uint32_t)counts);
    SYSTICK_VAL = 0U; // Takes the new value over at once
    __asm volatile("dsb");
    ICSR          = PENDSTCLR;
    SYSTICK_CTRL |= TICKINT;
    while (SYSTICK_VAL == 0U)
    {
        // It takes the value over with its next count
    }
    SYSTICK_LOAD = period; // For the one after
}

static uint32_t
s_usSinceTick
(
    void
)
{
    const uint32_t period = SYSTICK_LOAD;
    return (uint32_t)(((uint64_t)(period - SYSTICK_VAL) * 1000000U) /
                      ((uint64_t)(period + 1U) * configTICK_RATE_HZ));
}

#endif

#endif /* configUSE_TICKLESS_IDLE */
