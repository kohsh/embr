/**
 * @file main.c
 * @brief Two tasks erase and program the flash, each a sector of its own, while two others run
 *        code from it. With two cores, each core has one of both kinds.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/flash.h>
#include <embr/os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define PAIRS       2U
#define ROUNDS      10U
#define DATA_BYTES  512U
#define STACK_BYTES 2048U
#define ALL_WRITERS ((1UL << PAIRS) - 1U)

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t         s_writers[PAIRS];
static embrOsTaskObj_t         s_runners[PAIRS];
static embrOsTaskObj_t         s_watcher;
static EMBR_OS_ALIGNED uint8_t s_writerStacks[PAIRS][STACK_BYTES];
static EMBR_OS_ALIGNED uint8_t s_runnerStacks[PAIRS][STACK_BYTES];
static EMBR_OS_ALIGNED uint8_t s_watcherStack[STACK_BYTES];
static embrHalFlashObj_t       s_flash[PAIRS];
static uint8_t                 s_data[PAIRS][DATA_BYTES];
static uint8_t                 s_back[PAIRS][DATA_BYTES];
static volatile uint32_t       s_done = 0U; /**< A bit per writer that is. */
static volatile uint32_t s_counts[PAIRS];   /**< What the others have done. */

/* ==== Forward Declarations ================================================ */

static uint8_t s_core(uint32_t index);
static void    s_start(
    embrOsTaskObj_t  *pTask,
    embrOsTaskEntry_t entry,
    uint32_t          index,
    uint8_t           priority,
    void             *pStack
);
static void s_write(void *pArg);
static void s_run(void *pArg);
static void s_watch(void *pArg);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
    embrExampleInit("shared_flash");
    const embrHalFlashConfig_t all = {0};
    embrHalFlashInfo_t         info;
    embrHalFlashSector_t       last;
    embrExampleRequire(embrHalFlashCreate(&s_flash[0], &all), "no flash");
    (void)embrHalFlashGetInfo(&s_flash[0].iface, &info);
    (void)embrHalFlashGetSector(&s_flash[0].iface, info.sizeBytes - 1U, &last);
    for (uint32_t i = 0U; i < PAIRS; ++i)
    {
        const embrHalFlashConfig_t region = {
            .start     = last.offset - (i * last.sizeBytes),
            .sizeBytes = last.sizeBytes,
        };
        embrExampleRequire(
            embrHalFlashCreate(&s_flash[i], &region), "no region"
        );
    }
    for (uint32_t i = 0U; i < PAIRS; ++i)
    {
        s_start(&s_writers[i], s_write, i, 2U, s_writerStacks[i]);
        s_start(&s_runners[i], s_run, i, 1U, s_runnerStacks[i]);
    }
    s_start(&s_watcher, s_watch, 0U, 3U, s_watcherStack);
    embrExampleRequire(embrOsKernelRun() == EMBR_OS_OK, "no kernel");
    return 0;
}

/* ==== Static Function Implementations ===================================== */

/** @brief One of each kind on each core, if there are two. */
static uint8_t
s_core
(
    uint32_t index
)
{
#if defined(EMBR_OS_CORES) && EMBR_OS_CORES > 1
    return EMBR_OS_CORE(index);
#else
    (void)index;
    return EMBR_OS_ANY_CORE;
#endif
}

static void
s_start
(
    embrOsTaskObj_t  *pTask,
    embrOsTaskEntry_t entry,
    uint32_t          index,
    uint8_t           priority,
    void             *pStack
)
{
    const embrOsTaskConfig_t config = {
        .pName    = "flash",
        .entry    = entry,
        .pArg     = (void *)(uintptr_t)index,
        .priority = priority,
        .core     = s_core(index),
    };
    embrExampleRequire(
        embrOsTaskStart(pTask, &config, pStack, STACK_BYTES) == EMBR_OS_OK,
        "no task"
    );
}

/** @brief Erases, programs and reads back, with other data each time. */
static void
s_write
(
    void *pArg
)
{
    const uint32_t        index  = (uint32_t)(uintptr_t)pArg;
    const embrHalFlash_t *pFlash = &s_flash[index].iface;
    for (uint32_t round = 0U; round < ROUNDS; ++round)
    {
        memset(s_data[index], (int)((index << 4U) | round), DATA_BYTES);
        embrExampleRequire(
            embrHalFlashErase(pFlash, 0U, 4096U) == EMBR_HAL_OK, "erase"
        );
        embrExampleRequire(
            embrHalFlashProgram(pFlash, 0U, s_data[index], DATA_BYTES) ==
                EMBR_HAL_OK,
            "program"
        );
        (void)embrHalFlashRead(pFlash, 0U, s_back[index], DATA_BYTES);
        embrExampleRequire(
            memcmp(s_data[index], s_back[index], DATA_BYTES) == 0, "read back"
        );
        (void)embrOsSleepMs(1U);
    }
    (void)embrHalAtomicFetchOrU32(&s_done, 1UL << index);
}

/** @brief Has something to do all the time, in the flash. */
static void
s_run
(
    void *pArg
)
{
    const uint32_t index = (uint32_t)(uintptr_t)pArg;
    while (!embrOsTaskShouldStop())
    {
        s_counts[index] = s_counts[index] + 1U;
    }
}

static void
s_watch
(
    void *pArg
)
{
    (void)pArg;
    uint32_t before[PAIRS] = {0U};
    while (embrHalAtomicLoadU32Acq(&s_done) != ALL_WRITERS)
    {
        (void)embrOsSleepMs(1U);
    }
    // Both others still run.
    for (uint32_t i = 0U; i < PAIRS; ++i)
    {
        before[i] = s_counts[i];
    }
    (void)embrOsSleepMs(50U);
    for (uint32_t i = 0U; i < PAIRS; ++i)
    {
        embrExampleRequire(s_counts[i] != before[i], "a task stands still");
    }
    embrExamplePass();
}
