/**
 * @file main.c
 * @brief The chip is off until the time or a pin turns it on again. Each time the program
 *        starts at its beginning, with nothing but a few bytes that it had kept.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/example/loop_pins.h>
#include <embr/hal/power.h>
#include <embr/hal/retained.h>
#include <embr/hal/system.h>
#include <embr/hal/watchdog.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define SLEEP_MS    250U
#define LONG_MS     5000U /**< The pin comes sooner. */
#define WATCHDOG_MS 2000U

#if defined(ESP_PLATFORM)
#define TIMES 3U /**< Each start takes the emulator many seconds. */
#else
#define TIMES 10U
#endif

/* ==== Type Definitions ==================================================== */

typedef enum step
{
    STEP_TIME,
    STEP_PIN,
    STEP_WATCHDOG,
    STEP_RESET,
} step_t;

/** @brief What the program must know when it starts anew. */
typedef struct progress
{
    uint32_t step;
    uint32_t wakeUps;
} progress_t;

/* ==== Static Variables ==================================================== */

static const embrHalWakePin_t kPin = {
    .pin   = EMBR_EXAMPLE_PIN_WAKE,
    .pull  = EMBR_HAL_GPIO_PULL_DOWN,
    .bHigh = true,
};

/* ==== Forward Declarations ================================================ */

static void s_turnOff(uint32_t ms);
static void s_requireWokenBy(uint32_t reason);
static void s_requireCause(embrHalResetCause_t cause, const char *pReason);
static void s_goOn(progress_t *pProgress, step_t step);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("sleep_off");
    progress_t progress = {.step = STEP_TIME};
    if (embrHalSystemResetCause() == EMBR_HAL_RESET_POWER)
    {
        embrExampleRequire(
            !embrHalSleepLastWake(NULL, NULL), "it woke from nothing"
        );
        embrExampleRequire(
            !embrHalRetainedLoad(&progress, sizeof progress),
            "kept without power"
        );
        s_goOn(&progress, STEP_TIME);
        s_turnOff(SLEEP_MS);
    }
    embrExampleRequire(
        embrHalRetainedLoad(&progress, sizeof progress), "nothing was kept"
    );
    ++progress.wakeUps;
    embrExamplePrintValue("wake-up", progress.wakeUps);

    switch (progress.step)
    {
        case STEP_TIME:
            s_requireWokenBy(EMBR_HAL_WAKE_TIME);
            if (progress.wakeUps < TIMES)
            {
                s_goOn(&progress, STEP_TIME);
                s_turnOff(SLEEP_MS);
            }
            s_goOn(&progress, STEP_PIN);
            s_turnOff(LONG_MS);
            break;
        case STEP_PIN:
            s_requireWokenBy(EMBR_HAL_WAKE_PIN);
            s_goOn(&progress, STEP_WATCHDOG);
            embrExampleRequire(
                embrHalWatchdogStart(WATCHDOG_MS) == EMBR_HAL_OK, "no watchdog"
            );
            s_turnOff(SLEEP_MS);
            break;
        case STEP_WATCHDOG:
            s_requireWokenBy(EMBR_HAL_WAKE_TIME);
            s_goOn(&progress, STEP_RESET);
            embrHalSystemReset();
        default:
        {
            embrHalSleepResult_t result = {0};
            s_requireCause(EMBR_HAL_RESET_SOFTWARE, "not from the reset call");
            embrExampleRequire(
                !embrHalSleepLastWake(NULL, &result), "a reset isn't a wake-up"
            );
            embrExamplePass();
        }
    }
    return 0;
}

/* ==== Static Function Implementations ===================================== */

/** @brief Off for @p ms, or until the pin rises. */
static void
s_turnOff
(
    uint32_t ms
)
{
    embrHalSleepConfig_t config = {
        .deepest     = EMBR_HAL_SLEEP_OFF,
        .wakeAfterMs = WATCHDOG_MS + 1U,
        .pPins       = &kPin,
        .pinCount    = 1U,
    };
    if (ms < WATCHDOG_MS && embrHalSleepCheck(&config) == EMBR_HAL_INVALID)
    {
        embrExamplePrint("the watchdog wouldn't let it sleep longer\n");
    }
    config.wakeAfterMs = ms;
    (void)embrHalSleep(&config, NULL);
    embrExampleRequire(false, "it is still on");
}

static void
s_requireWokenBy
(
    uint32_t reason
)
{
    const embrHalSleepConfig_t config = {.pPins = &kPin, .pinCount = 1U};
    embrHalSleepResult_t       result = {0};
    s_requireCause(EMBR_HAL_RESET_WAKE, "not from being off");
    embrExampleRequire(
        embrHalSleepLastWake(&config, &result), "it didn't wake"
    );
    embrExamplePrintValue("woken by", result.wokenBy);
    embrExampleRequire(result.level == EMBR_HAL_SLEEP_OFF, "it wasn't off");
    embrExampleRequire(result.wokenBy == reason, "by something else");
    embrExampleRequire(
        result.pins == (reason == EMBR_HAL_WAKE_PIN ? 1U : 0U), "not that pin"
    );
}

static void
s_requireCause
(
    embrHalResetCause_t cause,
    const char         *pReason
)
{
    embrExampleRequire(embrHalSystemResetCause() == cause, pReason);
}

/** @brief Keeps where to go on. */
static void
s_goOn
(
    progress_t *pProgress,
    step_t      step
)
{
    pProgress->step = (uint32_t)step;
    embrExampleRequire(
        embrHalRetainedSave(pProgress, sizeof *pProgress), "nothing can be kept"
    );
}
