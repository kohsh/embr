/**
 * @file main.c
 * @brief The microsecond clock and timers: a period that doesn't drift, one-shots in
 *        order, and a timer that is stopped for good.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/system.h>
#include <embr/hal/timer.h>

/* ==== Constants =========================================================== */

#define PERIOD_US 1000U
#define PERIODS   100U
#define SHOTS     4U

/* ==== Static Variables ==================================================== */

static embrHalTimer_t    s_periodic;
static embrHalTimer_t    s_shots[SHOTS];
static volatile uint32_t s_ticks = 0U;
static volatile uint32_t s_order = 0U; /**< The shots' numbers, a digit each. */
static uint64_t s_latest = 0U; /**< The longest delay of a period, in us. */
static uint64_t s_start  = 0U;

/* ==== Forward Declarations ================================================ */

static void s_onPeriod(void *pCtx);
static void s_onShot(void *pCtx);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("timer");
    embrExampleLedInit();
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 4U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");

    // The clock against the tick, which runs on another timer.
    const uint32_t tick = embrHalSystemGetTickMs();
    const uint64_t us   = embrHalClockUs();
    embrHalSystemDelayMs(100U);
    const uint32_t took  = (uint32_t)(embrHalClockUs() - us);
    const uint32_t ticks = embrHalSystemGetTickMs() - tick;
    embrExamplePrintValue("us in 100 ms", took);
    embrExampleRequire(
        took + 1100U >= ticks * 1000U && took <= (ticks + 2U) * 1000U,
        "the clock and the tick disagree"
    );
    const uint64_t before = embrHalClockUs();
    embrHalClockDelayUs(250U);
    const uint32_t waited = (uint32_t)(embrHalClockUs() - before);
    embrExampleRequire(waited >= 250U && waited < 400U, "delay of 250 us");

    // The LED turns over each period: twin.py measures it from outside.
    embrHalTimerInit(&s_periodic, s_onPeriod, NULL);
    embrExampleRequire(
        embrHalTimerStartPeriodic(&s_periodic, 10U) == EMBR_HAL_INVALID,
        "took a period that is too short"
    );
    s_start = embrHalClockUs();
    embrExampleRequire(
        embrHalTimerStartPeriodic(&s_periodic, PERIOD_US) == EMBR_HAL_OK,
        "no periodic timer"
    );
    while (embrHalAtomicLoadU32Acq(&s_ticks) < PERIODS)
    {
    }
    embrHalTimerStop(&s_periodic);
    const uint32_t stopped = embrHalAtomicLoadU32Acq(&s_ticks);
    embrHalClockDelayUs(3U * PERIOD_US);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_ticks) == stopped, "ran after it was stopped"
    );
    embrExamplePrintValue("latest period, us", (uint32_t)s_latest);
    embrExampleRequire(s_latest < PERIOD_US / 2U, "a period came late");

    // Started in the wrong order, and one stopped before its time.
    static const uint32_t kDelays[SHOTS] = {900U, 300U, 1200U, 600U};
    for (uintptr_t i = 0U; i < SHOTS; ++i)
    {
        embrHalTimerInit(&s_shots[i], s_onShot, (void *)(i + 1U));
        (void)embrHalTimerStartOnce(&s_shots[i], kDelays[i]);
    }
    embrHalTimerStop(&s_shots[3]);
    embrExampleRequire(embrHalTimerIsRunning(&s_shots[2]), "isn't running");
    embrHalClockDelayUs(2000U);
    embrExampleRequire(!embrHalTimerIsRunning(&s_shots[2]), "still running");
    embrExamplePrintValue("order", embrHalAtomicLoadU32Acq(&s_order));
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_order) == 213U, "not in their order"
    );
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_onPeriod
(
    void *pCtx
)
{
    (void)pCtx;
    const uint32_t tick = embrHalAtomicLoadU32Acq(&s_ticks) + 1U;
    embrExampleLedSet((tick & 1U) != 0U);
    const uint64_t late =
        embrHalClockUs() - s_start - ((uint64_t)tick * PERIOD_US);
    if (late > s_latest)
    {
        s_latest = late;
    }
    embrHalAtomicStoreU32Rel(&s_ticks, tick);
}

static void
s_onShot
(
    void *pCtx
)
{
    const uint32_t order = embrHalAtomicLoadU32Acq(&s_order);
    embrHalAtomicStoreU32Rel(
        &s_order, (order * 10U) + (uint32_t)(uintptr_t)pCtx
    );
}
