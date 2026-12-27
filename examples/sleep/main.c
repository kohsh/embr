/**
 * @file main.c
 * @brief The core stops until a timer, a pin or the time wakes it, and an interrupt that
 *        comes at the worst moment isn't missed. The LED is on in each part.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/example/sweep.h>
#include <embr/hal/atomic.h>
#include <embr/hal/sleep.h>
#include <embr/hal/system.h>
#include <embr/hal/timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define BUSY_MS  20U
#define SLEEP_MS 100U
#define ROUNDS   400U /**< Past the last instruction before the core stops. */
#define MAX_LATE_US                                                            \
    100U /**< A missed interrupt costs up to the next tick, 1000. */

/* ==== Static Variables ==================================================== */

static embrHalTimer_t    s_timer;
static volatile uint32_t s_woken   = 0U;
static volatile uint32_t s_wokenUs = 0U; /**< When the interrupt came. */
static uint32_t          s_awakeUs = 0U; /**< When the program went on. */

/* ==== Forward Declarations ================================================ */

static void s_timerWakes(void);
static void s_timeWakes(void);
static void s_everyMoment(void);
static bool s_isWoken(void *pCtx);
static void s_onTimer(void *pCtx);
static void s_prepare(void);
static void s_run(void);
static void s_wake(void);
static bool s_isInTime(bool bInterrupted);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("sleep");
    embrExampleLedInit();
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 5U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    embrHalTimerInit(&s_timer, s_onTimer, NULL);

    // For comparison: a core that works all the time.
    embrExampleLedSet(true);
    const uint32_t start = embrHalSystemGetTickMs();
    while ((embrHalSystemGetTickMs() - start) < BUSY_MS)
    {
    }
    embrExampleLedSet(false);

    s_timerWakes();
    s_timeWakes();
    s_everyMoment();
    embrExamplePass();
}

/* ==== Static Function Implementations ===================================== */

static void
s_timerWakes
(
    void
)
{
    s_prepare();
    const uint32_t startUs = (uint32_t)embrHalClockUs();
    embrExampleLedSet(true);
    embrExampleRequire(
        embrHalTimerStartOnce(&s_timer, SLEEP_MS * 1000U) == EMBR_HAL_OK,
        "no timer"
    );
    s_run();
    embrExampleLedSet(false);
    const uint32_t sleptUs = s_awakeUs - startUs;
    embrExamplePrintValue("woken by a timer after us", sleptUs);
    embrExampleRequire(
        sleptUs >= SLEEP_MS * 1000U &&
            sleptUs < (SLEEP_MS * 1000U) + MAX_LATE_US,
        "it woke at the wrong time"
    );
}

static void
s_timeWakes
(
    void
)
{
    s_prepare();
    const uint32_t start = embrHalSystemGetTickMs();
    embrExampleLedSet(true);
    const embrHalStatus_t status = embrHalSleepUntil(s_isWoken, NULL, SLEEP_MS);
    embrExampleLedSet(false);
    const uint32_t sleptMs = embrHalSystemGetTickMs() - start;
    embrExamplePrintValue("gave up after ms", sleptMs);
    embrExampleRequire(status == EMBR_HAL_TIMEOUT, "nothing woke it");
    embrExampleRequire(
        sleptMs >= SLEEP_MS && sleptMs <= SLEEP_MS + 1U,
        "it gave up at the wrong time"
    );
}

/** @brief A pin's interrupt at every instruction on the way to sleep, and during it. */
static void
s_everyMoment
(
    void
)
{
    static const embrExampleSweep_t kSleep = {
        .pName     = "woken by a pin",
        .prepare   = s_prepare,
        .run       = s_run,
        .interrupt = s_wake,
        .isSound   = s_isInTime,
        .rounds    = ROUNDS,
    };
    embrExampleSweepInit();
    const embrExampleSweepResult_t result = embrExampleSweepRun(&kSleep);
    embrExampleRequire(result.rounds == ROUNDS, "the pin didn't come");
    embrExampleRequire(result.unsound == 0U, "an interrupt was missed");
}

static bool
s_isWoken
(
    void *pCtx
)
{
    (void)pCtx;
    return embrHalAtomicLoadU32Acq(&s_woken) != 0U;
}

static void
s_onTimer
(
    void *pCtx
)
{
    (void)pCtx;
    s_wake();
}

static void
s_prepare
(
    void
)
{
    embrHalAtomicStoreU32Rel(&s_woken, 0U);
}

static void
s_run
(
    void
)
{
    embrExampleRequire(
        embrHalSleepUntil(s_isWoken, NULL, 1000U) == EMBR_HAL_OK,
        "nothing woke it"
    );
    s_awakeUs = (uint32_t)embrHalClockUs();
}

static void
s_wake
(
    void
)
{
    embrHalAtomicStoreU32Rel(&s_wokenUs, (uint32_t)embrHalClockUs());
    embrHalAtomicStoreU32Rel(&s_woken, 1U);
}

static bool
s_isInTime
(
    bool bInterrupted
)
{
    return bInterrupted &&
           (s_awakeUs - embrHalAtomicLoadU32Acq(&s_wokenUs)) < MAX_LATE_US;
}
