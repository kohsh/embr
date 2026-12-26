/**
 * @file main.c
 * @brief What interrupts and the program share, with an interrupt at every
 *        instruction (`sweep.h`): first a race that is there on purpose, which the
 *        sweep must find, then the HAL's timers and pin interrupts.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/sweep.h>
#include <embr/hal/atomic.h>
#include <embr/hal/timer.h>

/* ==== Constants =========================================================== */

#define NEVER_US 1000000000U /**< A timer that isn't due during a sweep. */
#define SOON_US  100U        /**< Still in the list when the program goes on. */

/* ==== Static Variables ==================================================== */

static volatile uint32_t s_count = 0U;
static embrHalTimer_t    s_a;
static embrHalTimer_t    s_b;
static volatile uint32_t s_aCalls = 0U;
static volatile uint32_t s_bCalls = 0U;
static volatile bool     s_bAlive = false;
static volatile uint32_t s_dead   = 0U; /**< Calls while it was disabled. */

/* ==== Forward Declarations ================================================ */

static void s_countClear(void);
static void s_countUp(void);
static bool s_countIsTwo(bool bInterrupted);
static void s_timersClear(void);
static void s_timersRun(void);
static void s_timersInterrupt(void);
static bool s_timersAreSound(bool bInterrupted);
static void s_pinClear(void);
static void s_pinRun(void);
static void s_pinInterrupt(void);
static bool s_pinIsSound(bool bInterrupted);
static void s_onTimer(void *pCtx);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("irq_sweep");
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 5U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    embrHalTimerInit(&s_a, s_onTimer, (void *)&s_aCalls);
    embrHalTimerInit(&s_b, s_onTimer, (void *)&s_bCalls);
    embrExampleSweepInit();

    // A count without protection. If no round loses one, the interrupt never came
    // between the load and the store, and the sweeps below would prove nothing.
    static const embrExampleSweep_t kRace = {
        .pName     = "a race, on purpose",
        .prepare   = s_countClear,
        .run       = s_countUp,
        .interrupt = s_countUp,
        .isSound   = s_countIsTwo,
    };
    embrExampleSweepResult_t result = embrExampleSweepRun(&kRace);
    embrExampleRequire(result.unsound > 0U, "the sweep missed the race");

    static const embrExampleSweep_t kTimers = {
        .pName     = "timers",
        .prepare   = s_timersClear,
        .run       = s_timersRun,
        .interrupt = s_timersInterrupt,
        .isSound   = s_timersAreSound,
    };
    result = embrExampleSweepRun(&kTimers);
    embrExampleRequire(
        result.rounds > 50U, "the timers were hardly interrupted"
    );
    embrExampleRequire(result.unsound == 0U, "timers");

    static const embrExampleSweep_t kPin = {
        .pName     = "pin interrupts",
        .prepare   = s_pinClear,
        .run       = s_pinRun,
        .interrupt = s_pinInterrupt,
        .isSound   = s_pinIsSound,
    };
    result = embrExampleSweepRun(&kPin);
    embrExampleRequire(result.rounds > 20U, "the pin was hardly interrupted");
    embrExampleRequire(result.unsound == 0U, "pin interrupts");
    embrExamplePass();
}

/* ==== Static Functions: The Race ========================================== */

static void
s_countClear
(
    void
)
{
    s_count = 0U;
}

static void
s_countUp
(
    void
)
{
    s_count = s_count + 1U;
}

static bool
s_countIsTwo
(
    bool bInterrupted
)
{
    return s_count == (bInterrupted ? 2U : 1U);
}

/* ==== Static Functions: Timers ============================================ */

static void
s_timersClear
(
    void
)
{
    embrHalTimerStop(&s_a);
    embrHalTimerStop(&s_b);
    s_aCalls = 0U;
    s_bCalls = 0U;
}

/** @brief The program works on a, the interrupt on b, in the same list. */
static void
s_timersRun
(
    void
)
{
    (void)embrHalTimerStartOnce(&s_a, NEVER_US);
    embrHalTimerStop(&s_a);
    (void)embrHalTimerStartOnce(&s_a, NEVER_US / 2U);
}

static void
s_timersInterrupt
(
    void
)
{
    (void)embrHalTimerStartOnce(&s_b, SOON_US); // Goes in before a
}

static bool
s_timersAreSound
(
    bool bInterrupted
)
{
    // b comes, once, if the interrupt started it; a is still to come and can be
    // stopped.
    if (bInterrupted)
    {
        embrHalClockDelayUs(2U * SOON_US);
    }
    const bool bWaiting = embrHalTimerIsRunning(&s_a);
    embrHalTimerStop(&s_a);
    return bWaiting && !embrHalTimerIsRunning(&s_a) &&
           !embrHalTimerIsRunning(&s_b) &&
           embrHalAtomicLoadU32Acq(&s_aCalls) == 0U &&
           embrHalAtomicLoadU32Acq(&s_bCalls) == (bInterrupted ? 1U : 0U);
}

static void
s_onTimer
(
    void *pCtx
)
{
    volatile uint32_t *pCalls = (volatile uint32_t *)pCtx;
    embrHalAtomicStoreU32Rel(pCalls, embrHalAtomicLoadU32Acq(pCalls) + 1U);
}

/* ==== Static Functions: Pin Interrupts ==================================== */

static void
s_pinClear
(
    void
)
{
    s_dead   = 0U;
    s_bAlive = true;
}

/** @brief After disabling it, what the callback uses is gone. */
static void
s_pinRun
(
    void
)
{
    embrHalGpioIrqDisable(embrExampleSweepPin());
    embrHalAtomicStoreBoolRel(&s_bAlive, false);
}

static void
s_pinInterrupt
(
    void
)
{
    if (!embrHalAtomicLoadBoolAcq(&s_bAlive))
    {
        s_dead = s_dead + 1U;
    }
}

static bool
s_pinIsSound
(
    bool bInterrupted
)
{
    (void)bInterrupted;
    return s_dead == 0U;
}
