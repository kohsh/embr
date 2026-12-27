/**
 * @file main.c
 * @brief Two tasks that mostly wait: in between, the core stands still, and neither misses
 *        a turn. The LED is on in each part.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/system.h>
#include <embr/os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define TASKS       3U
#define STACK_BYTES 4096U
#define BUSY_MS     20U
#define WATCH_MS    700U
#define A_MS        10U
#define B_MS        7U

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t         s_tasks[TASKS];
static EMBR_OS_ALIGNED uint8_t s_stacks[TASKS][STACK_BYTES];
static volatile uint32_t       s_turns[2] = {0U, 0U};
static volatile uint32_t       s_run      = 0U;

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
static void s_checkTurns(uint32_t which, uint32_t periodMs);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("os_idle");
    embrExampleLedInit();
    embrExampleRequire(
        s_start(2U, "main", s_mainTask, NULL, EMBR_OS_PRIORITY_HIGH), "no task"
    );
    embrExampleRequire(embrOsKernelRun() == EMBR_OS_OK, "no kernel");
    return 0; // Where it ran already, on ESP-IDF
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
    const uint64_t start = embrOsNowMs64();
    while ((embrOsNowMs64() - start) < BUSY_MS)
    {
    }
    embrExampleLedSet(false);

    embrHalAtomicStoreU32Rel(&s_run, 1U);
    for (uintptr_t which = 0U; which < 2U; ++which)
    {
        embrExampleRequire(
            s_start(
                (uint32_t)which, "turn", s_turnTask, (void *)which,
                EMBR_OS_PRIORITY_NORMAL
            ),
            "no task"
        );
    }
    embrExampleLedSet(true);
    (void)embrOsSleepMs(WATCH_MS);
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
    uint64_t       last     = embrOsNowMs64();
    while (embrHalAtomicLoadU32Acq(&s_run) != 0U)
    {
        (void)embrOsSleepUntilNext(&last, periodMs);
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

/** @brief Starts one of the tasks above. */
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
