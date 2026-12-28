/**
 * @file main.c
 * @brief What `embr/os/os.h` promises (`src/os/contract/`), in a Zephyr application: first
 *        from `main()`, a thread that Embr hasn't started, then from a task of Embr's.
 */

/* ==== Application Includes ================================================ */
#include "cases.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== System Includes ===================================================== */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define STACK_BYTES 4096U

/* A counter of this board's own, which has nothing to do with the kernel's clock. */
#if defined(CONFIG_BOARD_MPS2_AN385) || defined(CONFIG_BOARD_MPS2_AN386)
#define COUNTER          (*(volatile const uint32_t *)0x40028018UL)
#define COUNTER_PRESCALE (*(volatile uint32_t *)0x4002801CUL)
#define COUNTER_MHZ      25U
#endif

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t s_task;
static void (*s_interrupt)(void *pCtx) = NULL;
static void             *s_pCtx        = NULL;
static atomic_t          s_done;
static atomic_t          s_failures;
static volatile uint32_t s_overflowing = 0U;
EMBR_OS_STACK(s_stack, STACK_BYTES);

/* ==== Forward Declarations ================================================ */

static void s_runAll(void *pWho);
static void s_onTimer(struct k_timer *pTimer);
static void s_onFatal(void *pCtx, const char *pReason, const char *pTask);

K_TIMER_DEFINE(s_timer, s_onTimer, NULL);

/* ==== Function Implementations ============================================ */

int
main
(
    void
)
{
#ifdef COUNTER_MHZ
    COUNTER_PRESCALE = COUNTER_MHZ - 1U;
#endif
    embrOsOnFatal(s_onFatal, NULL);
    if (embrOsKernelRun() != EMBR_OS_OK ||
        embrOsTaskSetPriority(embrOsTaskSelf(), EMBR_OS_PRIORITY_NORMAL) !=
            EMBR_OS_OK)
    {
        printk("FAIL: main() isn't a task\n");
        return 0;
    }
    s_runAll("main()");
    static const embrOsTaskConfig_t kTask = {
        .pName    = "runner",
        .entry    = s_runAll,
        .pArg     = "a task",
        .priority = EMBR_OS_PRIORITY_NORMAL,
    };
    if (embrOsTaskStart(&s_task, &kTask, s_stack, sizeof s_stack) !=
            EMBR_OS_OK ||
        embrOsTaskJoin(&s_task, EMBR_OS_WAIT_FOREVER) != EMBR_OS_OK)
    {
        printk("FAIL: no task\n");
        return 0;
    }
    if (atomic_get(&s_failures) != 0)
    {
        printk("FAIL: a promise is broken\n");
        return 0;
    }
#ifdef CONFIG_HW_STACK_PROTECTION
    s_overflowing = 1U;
    embrOsZephyrOverflow();
    printk("FAIL: the overflow wasn't seen\n");
#else
    printk("PASS\n");
#endif
    return 0;
}

void
embrOsContractFail
(
    const char *pFile,
    int         line,
    const char *pWhat
)
{
    printk("BROKEN %s:%d: %s\n", pFile, line, pWhat);
    (void)atomic_inc(&s_failures);
}

uint64_t
embrOsContractNowUs
(
    void
)
{
#ifdef COUNTER_MHZ
    // It starts over after 71 minutes, and a run takes less.
    return COUNTER;
#else
    return k_cyc_to_us_floor64(k_cycle_get_64());
#endif
}

void
embrOsContractUntilWaiting
(
    uint32_t count
)
{
    (void)count;
    if (embrOsSleepMs(20U) != EMBR_OS_OK)
    {
        embrOsContractFail(__FILE__, __LINE__, "no sleep");
    }
}

void
embrOsContractInterrupt
(
    void (*fn)(void *pCtx),
    void *pCtx
)
{
    s_interrupt = fn;
    s_pCtx      = pCtx;
    (void)atomic_set(&s_done, 0);
    k_timer_start(&s_timer, K_USEC(5), K_NO_WAIT);
    while (atomic_get(&s_done) == 0)
    {
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_runAll
(
    void *pWho
)
{
    static const embrOsContractCase_t *(*const kParts[])(size_t *) = {
        embrOsContractTimeCases,  embrOsContractTaskCases,
        embrOsContractMutexCases, embrOsContractObjectCases,
        embrOsContractLaterCases, embrOsZephyrCases,
    };
    uint32_t passed  = 0U;
    uint32_t skipped = 0U;
    printk("From %s\n", (const char *)pWho);
    for (size_t part = 0U; part < ARRAY_SIZE(kParts); ++part)
    {
        size_t                      count  = 0U;
        const embrOsContractCase_t *pCases = kParts[part](&count);
        for (size_t i = 0U; i < count; ++i)
        {
            if (pCases[i].bOneCore && arch_num_cpus() > 1U)
            {
                ++skipped;
                continue;
            }
            const atomic_val_t before = atomic_get(&s_failures);
            pCases[i].run();
            const bool bOk = atomic_get(&s_failures) == before;
            printk("%s %s\n", bOk ? "ok    " : "FAILED", pCases[i].pName);
            passed += bOk ? 1U : 0U;
        }
    }
    printk("%u passed, %u skipped\n", passed, skipped);
}

/** @brief In the interrupt of the kernel's clock. */
static void
s_onTimer
(
    struct k_timer *pTimer
)
{
    (void)pTimer;
    s_interrupt(s_pCtx);
    (void)atomic_set(&s_done, 1);
}

/** @brief The last case of all: nothing runs after it. */
static void
s_onFatal
(
    void       *pCtx,
    const char *pReason,
    const char *pTask
)
{
    (void)pCtx;
    const bool bExpected = s_overflowing != 0U &&
                           strcmp(pReason, "stack overflow") == 0 &&
                           strcmp(pTask, "deep") == 0;
    printk("%s: %s in \"%s\"\n", bExpected ? "PASS" : "FAIL", pReason, pTask);
}
