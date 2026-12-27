/**
 * @file main.c
 * @brief The clocks stop too, until the time, a timer or a pin wakes the chip, and the
 *        program's clocks are right afterwards. The LED is on in each part.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/hal/atomic.h>
#include <embr/hal/power.h>
#include <embr/hal/pwm.h>
#include <embr/hal/system.h>
#include <embr/hal/timer.h>
#include <embr/hal/watchdog.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define SLEEP_MS      250U
#define PERIOD_US     40000U
#define PERIODS       25U
#define WATCHDOG_MS   800U
#define LONG_SLEEP_MS 3000U
#define BACKUP_MS     200U /**< Ends a round whose pin was missed. */
#define MAX_ROUNDS    9000U
#define PROMPT_MS     20U /**< A pin that was seen at once. */
#define ROUNDS_ASLEEP                                                          \
    50U /**< So many after the first that came during the sleep. */

/* ==== Static Variables ==================================================== */

static embrHalTimer_t    s_timer;
static volatile uint32_t s_ticks = 0U;
static embrHalGpioObj_t  s_window;

static const embrHalWakePin_t kPin = {.pin   = EMBR_EXAMPLE_PIN_IN,
                                      .pull  = EMBR_HAL_GPIO_PULL_DOWN,
                                      .bHigh = true};

static const embrHalPwmConfig_t kPwm = {
    .unit        = 3U,
    .channel     = EMBR_HAL_PWM_CH_1,
    .pin         = EMBR_EXAMPLE_PIN_PWM,
    .frequencyHz = 1000U,
};

/* ==== Forward Declarations ================================================ */

static void                 s_timeWakes(void);
static void                 s_timersWake(void);
static void                 s_isHeld(void);
static void                 s_pinWakes(void);
static void                 s_watchdogLives(void);
static void                 s_onTimer(void *pCtx);
static bool                 s_hasTicked(void *pCtx);
static embrHalSleepResult_t s_sleep(uint32_t ms, bool bPin);
static embrHalSleepResult_t
s_sleepUntil(uint32_t ms, bool bPin, embrHalSleepIsOverFn_t isOver);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("sleep_clocks");
    embrExampleRequire(
        embrHalSystemResetCause() != EMBR_HAL_RESET_WATCHDOG, "the watchdog bit"
    );
    embrExampleLedInit();
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 5U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    embrHalTimerInit(&s_timer, s_onTimer, NULL);

    s_timeWakes();
    s_timersWake();
    s_isHeld();
    s_pinWakes();
    s_watchdogLives();
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_timeWakes
(
    void
)
{
    (void)s_sleep(10U, false); // The first one measures the slow clock
    const uint32_t startMs = embrHalSystemGetTickMs();
    const uint64_t startUs = embrHalClockUs();
    embrExampleLedSet(true);
    const embrHalSleepResult_t result = s_sleep(SLEEP_MS, false);
    embrExampleLedSet(false);
    const uint32_t us = (uint32_t)(embrHalClockUs() - startUs);
    const uint32_t ms = embrHalSystemGetTickMs() - startMs;
    embrExamplePrintValue("slept us", us);
    embrExamplePrintValue("by the tick ms", ms);
    embrExampleRequire(result.level == EMBR_HAL_SLEEP_CLOCKS, "not deep");
    embrExampleRequire(result.wokenBy == EMBR_HAL_WAKE_TIME, "not by the time");
    embrExampleRequire(
        ms >= SLEEP_MS - 1U && ms <= SLEEP_MS + 2U &&
            us / 1000U >= SLEEP_MS - 1U && us / 1000U <= SLEEP_MS + 2U,
        "the program's clocks are wrong"
    );
}

/** @brief A periodic timer fires as often as it would have without any sleep. */
static void
s_timersWake
(
    void
)
{
    embrHalAtomicStoreU32Rel(&s_ticks, 0U);
    embrExampleLedSet(true);
    embrExampleRequire(
        embrHalTimerStartPeriodic(&s_timer, PERIOD_US) == EMBR_HAL_OK,
        "no timer"
    );
    uint32_t deep = 0U;
    while (!s_hasTicked(NULL))
    {
        // Asked again with interrupts off: the last tick may come right here.
        deep += s_sleepUntil(1000U, false, s_hasTicked).level ==
                        EMBR_HAL_SLEEP_CLOCKS
                    ? 1U
                    : 0U;
    }
    embrHalTimerStop(&s_timer);
    embrExampleLedSet(false);
    embrExamplePrintValue("deep sleeps for 25 periods", deep);
    embrExampleRequire(
        deep >= PERIODS && deep <= PERIODS + 2U, "it slept wrongly"
    );
}

static void
s_isHeld
(
    void
)
{
    embrHalSleepAllowAtMost(EMBR_HAL_SLEEP_CORE);
    embrExampleRequire(
        s_sleep(SLEEP_MS, false).level == EMBR_HAL_SLEEP_CORE,
        "nobody was asked"
    );
    embrHalSleepRelease(EMBR_HAL_SLEEP_CORE);

    // A PWM needs its clock, unless its output stands still.
    static embrHalPwmObj_t s_pwm;
    embrExampleRequire(
        embrHalPwmCreate(&s_pwm, &kPwm) && embrHalPwmStart(&s_pwm.iface),
        "no PWM"
    );
    embrExampleRequire(
        s_sleep(SLEEP_MS, false).level == EMBR_HAL_SLEEP_CLOCKS,
        "an idle PWM holds it"
    );
    embrHalPwmSetDuty(&s_pwm.iface, EMBR_HAL_PWM_DUTY_FULL / 2U);
    embrExampleRequire(
        s_sleep(SLEEP_MS, false).level == EMBR_HAL_SLEEP_CORE,
        "it stopped a PWM"
    );
    embrHalPwmSetDuty(&s_pwm.iface, 0U);
    embrExampleRequire(
        s_sleep(SLEEP_MS, false).level == EMBR_HAL_SLEEP_CLOCKS,
        "a PWM still holds it"
    );
}

/** @brief The pin rises at every instruction on the way to sleep, and during it. */
static void
s_pinWakes
(
    void
)
{
    static const embrHalGpioConfig_t kWindow = {
        .pin = EMBR_EXAMPLE_PIN_OUT, .mode = EMBR_HAL_GPIO_MODE_OUTPUT_PP};
    embrExampleRequire(embrHalGpioCreate(&s_window, &kWindow), "no window pin");
    uint32_t rounds = 0U;
    uint32_t asleep = 0U;
    uint32_t missed = 0U;
    while (asleep < ROUNDS_ASLEEP && rounds < MAX_ROUNDS)
    {
        embrHalGpioWrite(&s_window.iface, true);
        const embrHalSleepResult_t result = s_sleep(BACKUP_MS, true);
        embrHalGpioWrite(&s_window.iface, false);
        missed += (result.wokenBy & EMBR_HAL_WAKE_PIN) != 0U &&
                          result.pins == 1U && result.sleptMs < PROMPT_MS
                      ? 0U
                      : 1U;
        asleep += result.level == EMBR_HAL_SLEEP_CLOCKS ? 1U : 0U;
        ++rounds;
    }
    embrExamplePrintValue("woken by a pin, rounds", rounds);
    embrExamplePrintValue("  missed", missed);
    embrExampleRequire(asleep == ROUNDS_ASLEEP, "it never slept");
    embrExampleRequire(missed == 0U, "a pin was missed");
}

/** @brief The watchdog can't be stopped, so a long sleep comes in pieces. */
static void
s_watchdogLives
(
    void
)
{
    embrExampleRequire(
        embrHalWatchdogStart(WATCHDOG_MS) == EMBR_HAL_OK, "no watchdog"
    );
    embrExampleLedSet(true);
    const embrHalSleepResult_t result = s_sleep(LONG_SLEEP_MS, false);
    embrExampleLedSet(false);
    embrExamplePrintValue("with a watchdog, slept ms", result.sleptMs);
    embrExampleRequire(
        result.wokenBy == EMBR_HAL_WAKE_TIME, "it didn't sleep on"
    );
}

static void
s_onTimer
(
    void *pCtx
)
{
    (void)pCtx;
    embrHalAtomicStoreU32Rel(&s_ticks, embrHalAtomicLoadU32Acq(&s_ticks) + 1U);
}

static bool
s_hasTicked
(
    void *pCtx
)
{
    (void)pCtx;
    return embrHalAtomicLoadU32Acq(&s_ticks) >= PERIODS;
}

static embrHalSleepResult_t
s_sleep
(
    uint32_t ms,
    bool     bPin
)
{
    return s_sleepUntil(ms, bPin, NULL);
}

static embrHalSleepResult_t
s_sleepUntil
(
    uint32_t               ms,
    bool                   bPin,
    embrHalSleepIsOverFn_t isOver
)
{
    const embrHalSleepConfig_t config = {
        .deepest     = EMBR_HAL_SLEEP_CLOCKS,
        .wakeAfterMs = ms,
        .pPins       = &kPin,
        .pinCount    = bPin ? 1U : 0U,
        .isOver      = isOver,
    };
    embrHalSleepResult_t result = {0};
    embrExampleRequire(
        embrHalSleep(&config, &result) == EMBR_HAL_OK, "no sleep"
    );
    return result;
}
