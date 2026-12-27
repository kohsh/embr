/**
 * @file main.c
 * @brief Two tasks that mostly wait: in between, the core stands still, and neither misses
 *        a turn. The LED is on in each part.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/system.h>
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define STACK_WORDS 1024U
#define BUSY_MS     20U
#define WATCH_MS    700U
#define A_MS        10U
#define B_MS        7U

/* ==== Static Variables ==================================================== */

static embrOs_t          s_os;
static volatile uint32_t s_turns[2] = {0U, 0U};
static volatile uint32_t s_run      = 0U;

/* ==== Forward Declarations ================================================ */

static void s_mainTask(void *pArg);
static void s_turnTask(void *pArg);
static void s_checkTurns(uint32_t which, uint32_t periodMs);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    static const embrOsConfig_t kOs = {
        .preSchedNowMs   = embrHalSystemGetTickMs,
        .preSchedDelayMs = embrHalSystemDelayMs,
    };
    embrExampleInit("os_idle");
    embrExampleLedInit();
    s_os = embrOsCreate(&kOs);
    embrExampleRequire(
        embrOsTaskCreate(&s_os, s_mainTask, "main", STACK_WORDS, NULL, 3U) !=
            NULL,
        "no memory"
    );
    embrOsStartScheduler(&s_os);
    for (;;)
    {
        embrOsDelayMs(&s_os, 1000U);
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
    // For comparison: a core that works all the time.
    embrExampleLedSet(true);
    const uint32_t start = embrOsNowMs(&s_os);
    while ((embrOsNowMs(&s_os) - start) < BUSY_MS)
    {
    }
    embrExampleLedSet(false);

    embrHalAtomicStoreU32Rel(&s_run, 1U);
    for (uintptr_t which = 0U; which < 2U; ++which)
    {
        embrExampleRequire(
            embrOsTaskCreate(
                &s_os, s_turnTask, "turn", STACK_WORDS, (void *)which, 2U
            ) != NULL,
            "no memory"
        );
    }
    embrExampleLedSet(true);
    embrOsDelayMs(&s_os, WATCH_MS);
    embrExampleLedSet(false);
    embrHalAtomicStoreU32Rel(&s_run, 0U);

    s_checkTurns(0U, A_MS);
    s_checkTurns(1U, B_MS);
    embrExamplePass();
}

static void
s_turnTask
(
    void *pArg
)
{
    const uint32_t which    = (uint32_t)(uintptr_t)pArg;
    const uint32_t periodMs = (which == 0U) ? A_MS : B_MS;
    uint32_t       last     = embrOsNowMs(&s_os);
    while (embrHalAtomicLoadU32Acq(&s_run) != 0U)
    {
        embrOsDelayUntilMs(&s_os, &last, periodMs);
        embrHalAtomicStoreU32Rel(
            &s_turns[which], embrHalAtomicLoadU32Acq(&s_turns[which]) + 1U
        );
    }
}

static void
s_checkTurns
(
    uint32_t which,
    uint32_t periodMs
)
{
    const uint32_t turns = embrHalAtomicLoadU32Acq(&s_turns[which]);
    const uint32_t want  = WATCH_MS / periodMs;
    embrExamplePrintValue("turns", turns);
    embrExampleRequire(
        turns + 1U >= want && turns <= want + 1U, "it missed a turn"
    );
}
