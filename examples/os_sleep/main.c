/**
 * @file main.c
 * @brief The chip's clocks stop whenever no task has anything to do, and the tasks don't
 *        notice: they are as punctual as ever, and none misses a turn. A pin wakes it, too.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/hal/atomic.h>
#include <embr/hal/gpio.h>
#include <embr/hal/timer.h>
#include <embr/os/os.h>
#include <embr/os_hal/power.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define TASKS       3U
#define STACK_BYTES 4096U // ESP-IDF logs what embrOsHalPowerStart() sets
#define WATCH_MS    4000U
#define A_MS        90U /**< The LED, on and off. */
#define B_MS        70U
#define SIGNAL_PIN  1UL
#if defined(EMBR_EXAMPLE_BOARD_ESP32P4_PICO) ||                                \
    defined(EMBR_EXAMPLE_BOARD_ESP32S3_FEATHER)
#define MOST_LATE_US 10000U /**< ESP-IDF has to learn what waking up takes. */
#else
#define MOST_LATE_US 4000U
#endif

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t         s_tasks[TASKS];
static EMBR_OS_ALIGNED uint8_t s_stacks[TASKS][STACK_BYTES];
static volatile uint32_t       s_turns[2] = {0U, 0U};
static volatile uint32_t       s_late[2]  = {0U, 0U}; /**< At most, in us. */
static volatile uint32_t       s_run      = 1U;
static embrHalGpioObj_t        s_out;

static const embrHalWakePin_t kPin = {.pin   = EMBR_EXAMPLE_PIN_IN,
                                      .pull  = EMBR_HAL_GPIO_PULL_DOWN,
                                      .bHigh = true};

/* ==== Forward Declarations ================================================ */

static bool s_start(
    uint32_t          index,
    const char       *pName,
    embrOsTaskEntry_t entry,
    void             *pArg,
    uint8_t           priority
);
static void s_mainTask(void *pArg);
static void s_turnTask(void *pArg);
static void s_onPin(void *pCtx, const embrHalSleepResult_t *pResult);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("os_sleep");
    embrExampleLedInit();
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 6U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    static const embrHalGpioConfig_t kOut = {
        .pin = EMBR_EXAMPLE_PIN_OUT, .mode = EMBR_HAL_GPIO_MODE_OUTPUT_PP};
    embrExampleRequire(embrHalGpioCreate(&s_out, &kOut), "no pin");
    embrExampleRequire(
        s_start(2U, "main", s_mainTask, NULL, EMBR_OS_PRIORITY_HIGH), "no task"
    );
    embrExampleRequire(embrOsKernelRun() == EMBR_OS_OK, "no kernel");
    for (;;) // Where it ran already, on ESP-IDF
    {
        (void)embrOsSleepMs(1000U);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_mainTask
(
    void *pArg
)
{
    (void)pArg;
    const embrOsHalPowerPolicy_t policy = {
        .deepest   = EMBR_HAL_SLEEP_CLOCKS,
        .minIdleMs = 5U,
        .pPins     = &kPin,
        .pinCount  = 1U,
        .onPin     = s_onPin,
        .pCtx      = embrOsTaskSelf(),
    };
    embrExampleRequire(embrOsHalPowerStart(&policy) == EMBR_OS_OK, "no policy");

    const uint64_t startMs = embrOsNowMs64();
    const uint64_t startUs = embrHalClockUs();
    embrExampleRequire(
        s_start(0U, "led", s_turnTask, (void *)0U, EMBR_OS_PRIORITY_NORMAL) &&
            s_start(
                1U, "turn", s_turnTask, (void *)1U, EMBR_OS_PRIORITY_NORMAL
            ),
        "no task"
    );
    // Meanwhile this task waits for a pin, which rises a while after the other one, later
    // each time, and falls when that one rises again.
    uint32_t pins = 0U;
    for (;;)
    {
        const uint32_t gone = (uint32_t)(embrOsNowMs64() - startMs);
        embrHalGpioWrite(&s_out.iface, true);
        uint32_t bits = 0U;
        if (gone >= WATCH_MS ||
            embrOsTaskWaitSignal(SIGNAL_PIN, &bits, WATCH_MS - gone) !=
                EMBR_OS_OK)
        {
            break;
        }
        ++pins;
        embrHalGpioWrite(&s_out.iface, false);
    }
    embrHalAtomicStoreU32Rel(&s_run, 0U);
    embrOsHalPowerStop();

    const uint32_t kernelMs = (uint32_t)(embrOsNowMs64() - startMs);
    const uint32_t clockMs  = (uint32_t)((embrHalClockUs() - startUs) / 1000U);
    embrExamplePrintValue("by the kernel ms", kernelMs);
    embrExamplePrintValue("by the clock ms", clockMs);
    embrExamplePrintValue("turns of the LED", s_turns[0]);
    embrExamplePrintValue("  late at most, us", s_late[0]);
    embrExamplePrintValue("turns of the other", s_turns[1]);
    embrExamplePrintValue("  late at most, us", s_late[1]);
    embrExampleRequire(
        kernelMs + 2U >= clockMs && clockMs + 2U >= kernelMs,
        "the kernel's time is wrong"
    );
    embrExampleRequire(
        s_turns[0] >= WATCH_MS / A_MS - 1U && s_turns[0] <= WATCH_MS / A_MS &&
            s_turns[1] >= WATCH_MS / B_MS - 1U && s_turns[1] <= WATCH_MS / B_MS,
        "a task missed a turn"
    );
    embrExampleRequire(
        s_late[0] < MOST_LATE_US && s_late[1] < MOST_LATE_US, "a task was late"
    );
    embrExamplePrintValue("woken by a pin, times", pins);
    embrExampleRequire(pins >= 3U, "the pin woke nobody");
    embrExamplePass();
}

static void
s_turnTask
(
    void *pArg
)
{
    const uint32_t which   = (uint32_t)(uintptr_t)pArg;
    const uint32_t period  = (which == 0U) ? A_MS : B_MS;
    uint64_t       next    = embrOsNowMs64();
    const uint64_t startUs = embrHalClockUs();
    uint32_t       turns   = 0U;
    for (;;)
    {
        (void)embrOsSleepUntilNext(&next, period);
        if (embrHalAtomicLoadU32Acq(&s_run) == 0U)
        {
            break;
        }
        ++turns;
        const uint64_t dueUs = startUs + ((uint64_t)turns * period * 1000U);
        const uint64_t nowUs = embrHalClockUs();
        const uint32_t late  = nowUs > dueUs ? (uint32_t)(nowUs - dueUs) : 0U;
        if (late > s_late[which])
        {
            s_late[which] = late;
        }
        if (which == 0U)
        {
            embrExampleLedSet((turns & 1U) != 0U);
        }
        s_turns[which] = turns;
    }
}

/** @brief In the idle task. */
static void
s_onPin
(
    void                       *pCtx,
    const embrHalSleepResult_t *pResult
)
{
    (void)pResult;
    (void)embrOsTaskSignal((embrOsTaskRef_t)pCtx, SIGNAL_PIN);
}

static bool
s_start
(
    uint32_t          index,
    const char       *pName,
    embrOsTaskEntry_t entry,
    void             *pArg,
    uint8_t           priority
)
{
    const embrOsTaskConfig_t config = {
        .pName = pName, .entry = entry, .pArg = pArg, .priority = priority};
    return embrOsTaskStart(
               &s_tasks[index], &config, s_stacks[index], STACK_BYTES
           ) == EMBR_OS_OK;
}
