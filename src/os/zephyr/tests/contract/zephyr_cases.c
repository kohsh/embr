/**
 * @file zephyr_cases.c
 * @brief What only holds on Zephyr: its own threads beside Embr's tasks, and any stack.
 */

/* ==== Application Includes ================================================ */
#include "cases.h"

#include <common/port.h>

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== System Includes ===================================================== */
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

/* ==== Constants =========================================================== */

#define STACK_BYTES 1024U
#define ROUNDS      200U
#define SOON_MS     2000U

/* ==== Static Variables ==================================================== */

EMBR_OS_QUEUE_TYPE(
    counts,
    uint32_t,
    2
)

static embrOsTaskObj_t  s_task;
static embrOsTaskObj_t  s_early;
static embrOsStatus_t   s_tooEarly = EMBR_OS_OK; /**< Before the kernel runs. */
static embrOsStatus_t   s_inTime   = EMBR_OS_INVALID; /**< Before main(). */
static uint32_t         s_earlyRan = 0U;
static embrOsMutexObj_t s_mutex;
static counts_t         s_queue;
static uint32_t         s_sum = 0U; /**< Read after the join. */
static struct k_thread  s_thread;
static K_THREAD_STACK_DEFINE(s_threadStack, STACK_BYTES);
static EMBR_OS_ALIGNED uint8_t s_stack[STACK_BYTES + 65U];
EMBR_OS_STACK(s_earlyStack, STACK_BYTES);

/* ==== Static Function Implementations ===================================== */

static void
s_countEarly
(
    void *pArg
)
{
    *(uint32_t *)pArg += 1U;
}

static embrOsStatus_t
s_startEarly
(
    void
)
{
    static const embrOsTaskConfig_t kEarly = {
        .pName    = "early",
        .entry    = s_countEarly,
        .pArg     = &s_earlyRan,
        .priority = EMBR_OS_PRIORITY_HIGH,
    };
    return embrOsTaskStart(
        &s_early, &kEarly, s_earlyStack, sizeof s_earlyStack
    );
}

static int
s_onPreKernel
(
    void
)
{
    s_tooEarly = embrOsContext() == EMBR_OS_CONTEXT_STARTUP ? s_startEarly()
                                                            : EMBR_OS_INVALID;
    return 0;
}

static int
s_onPostKernel
(
    void
)
{
    s_inTime = s_startEarly();
    return 0;
}

SYS_INIT(s_onPreKernel, PRE_KERNEL_1, 0);
SYS_INIT(s_onPostKernel, POST_KERNEL, 0);

static void
s_tasksStartBeforeMain
(
    void
)
{
    static embrOsTaskInfo_t s_list[12];
    static embrOsTaskWork_t s_work[12];
    CONTRACT_REQUIRE(s_tooEarly == EMBR_OS_CONTEXT);
    CONTRACT_REQUIRE(s_inTime == EMBR_OS_OK);
    // The first time it has ended and isn't joined; the second time it is started anew.
    if (embrOsTaskRef(&s_early) == NULL)
    {
        CONTRACT_STATUS(s_startEarly(), EMBR_OS_OK);
    }
    CONTRACT_STATUS(embrOsSleepMs(5U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_earlyRan > 0U);
    s_earlyRan   = 0U;
    size_t count = 0U;
    CONTRACT_STATUS(embrOsTaskList(s_list, s_work, 12U, &count), EMBR_OS_OK);
    CONTRACT_REQUIRE(count >= 2U);
    for (size_t i = 0U; i < count; ++i)
    {
        CONTRACT_REQUIRE(s_list[i].task != embrOsTaskRef(&s_early));
    }
    CONTRACT_STATUS(embrOsTaskJoin(&s_early, SOON_MS), EMBR_OS_OK);
}

static void
s_receive
(
    void *pArg1,
    void *pArg2,
    void *pArg3
)
{
    (void)pArg1;
    (void)pArg2;
    (void)pArg3;
    uint32_t count = 0U;
    while (countsReceive(&s_queue, &count, SOON_MS) == EMBR_OS_OK &&
           count != 0U)
    {
        s_sum += count;
    }
}

/** For the bug where only tasks of Embr's can be woken. */
static void
s_aThreadOfZephyrsReceivesToo
(
    void
)
{
    s_sum = 0U;
    CONTRACT_STATUS(countsInit(&s_queue), EMBR_OS_OK);
    k_tid_t thread = k_thread_create(
        &s_thread, s_threadStack, K_THREAD_STACK_SIZEOF(s_threadStack),
        s_receive, NULL, NULL, NULL, K_PRIO_COOP(1), 0U, K_NO_WAIT
    );
    // With one place, which main() has, there is none for this one: it looks by itself.
    CONTRACT_STATUS(
        embrOsTaskSignal((embrOsTaskRef_t)thread, 1U),
        CONFIG_EMBR_OS_OTHER_THREADS > 1 ? EMBR_OS_OK : EMBR_OS_NO_MEMORY
    );
    for (uint32_t i = 1U; i <= ROUNDS; ++i)
    {
        CONTRACT_STATUS(countsSend(&s_queue, &i, SOON_MS), EMBR_OS_OK);
    }
    const uint32_t end = 0U;
    CONTRACT_STATUS(countsSend(&s_queue, &end, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(k_thread_join(thread, K_MSEC(SOON_MS)) == 0);
    CONTRACT_REQUIRE(s_sum == ROUNDS * (ROUNDS + 1U) / 2U);
}

/**
 * For the bug where a task looks, is woken, and only then waits. The contract meets that
 * moment on two cores; here it is made.
 */
static void
s_aWakeUpBeforeTheWaitCounts
(
    void
)
{
    const embrOsTaskRef_t self = embrOsTaskSelf();
    (void)embrOsPortAwait(embrOsPortUntil(1U)); // Takes one that is left over
    for (uint32_t i = 0U; i < 10U; ++i)
    {
        const uint64_t startUs = embrOsContractNowUs();
        CONTRACT_REQUIRE(!embrOsPortWake(self));
        CONTRACT_REQUIRE(embrOsPortAwait(embrOsPortUntil(SOON_MS)));
        CONTRACT_REQUIRE(embrOsContractNowUs() - startUs < 1000U * SOON_MS);
        // And only once.
        const uint64_t untilMs = embrOsPortUntil(20U);
        while (embrOsPortAwait(untilMs))
        {
        }
        CONTRACT_REQUIRE(embrOsContractNowUs() - startUs >= 20000U);
    }
}

static void
s_whoAmI
(
    void *pArg
)
{
    *(uint32_t *)pArg = embrOsTaskPriority(embrOsTaskSelf());
}

/** For the bug where Zephyr's guard needs a better aligned stack than EMBR_OS_STACK()'s. */
static void
s_aStackMayStartAnywhere
(
    void
)
{
    const embrOsTaskConfig_t config = {
        .pName    = "anywhere",
        .entry    = s_whoAmI,
        .pArg     = &s_sum,
        .priority = EMBR_OS_PRIORITY_HIGH,
    };
    // With a byte before and after it that aren't the task's.
    for (size_t start = 1U; start < 65U; ++start)
    {
        s_stack[start - 1U]          = 0x5AU;
        s_stack[start + STACK_BYTES] = 0xA5U;
        s_sum                        = 0U;
        CONTRACT_STATUS(
            embrOsTaskStart(&s_task, &config, &s_stack[start], STACK_BYTES),
            EMBR_OS_OK
        );
        CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
        CONTRACT_REQUIRE(s_sum == EMBR_OS_PRIORITY_HIGH);
        CONTRACT_REQUIRE(s_stack[start - 1U] == 0x5AU);
        CONTRACT_REQUIRE(s_stack[start + STACK_BYTES] == 0xA5U);
    }
}

/** For the bug where Zephyr undoes the change at the unlock, and nobody is told. */
static void
s_aHolderKeepsItsPriority
(
    void
)
{
    const embrOsTaskRef_t self = embrOsTaskSelf();
    const uint8_t         mine = embrOsTaskPriority(self);
    CONTRACT_STATUS(embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskSetPriority(self, EMBR_OS_PRIORITY_HIGH), EMBR_OS_UNSUPPORTED
    );
    CONTRACT_REQUIRE(embrOsTaskPriority(self) == mine);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskSetPriority(self, EMBR_OS_PRIORITY_HIGH), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskSetPriority(self, mine), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
}

static void
s_useTooMuch
(
    void *pArg
)
{
    volatile uint8_t *pDepth = (volatile uint8_t *)pArg;
    volatile uint8_t  here[128];
    here[0] = *pDepth;
    *pDepth = here[0] - 1U;
    if (here[0] != 0U)
    {
        s_useTooMuch(pArg);
    }
    here[1] = here[0]; // Used after the call, so that it isn't a loop
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsZephyrCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"TasksStartBeforeMain", s_tasksStartBeforeMain, false},
        {"AThreadOfZephyrsReceivesToo", s_aThreadOfZephyrsReceivesToo, false},
        {"AWakeUpBeforeTheWaitCounts", s_aWakeUpBeforeTheWaitCounts, false},
        {"AStackMayStartAnywhere", s_aStackMayStartAnywhere, false},
        {"AHolderKeepsItsPriority", s_aHolderKeepsItsPriority, false},
    };
    *pCount = ARRAY_SIZE(kCases);
    return kCases;
}

void
embrOsZephyrOverflow
(
    void
)
{
    static uint8_t                  s_depth = STACK_BYTES / 128U;
    static const embrOsTaskConfig_t kDeep   = {
        .pName    = "deep",
        .entry    = s_useTooMuch,
        .pArg     = &s_depth,
        .priority = EMBR_OS_PRIORITY_HIGH,
    };
    if (embrOsTaskStart(&s_task, &kDeep, s_stack, STACK_BYTES) != EMBR_OS_OK ||
        embrOsTaskJoin(&s_task, SOON_MS) != EMBR_OS_OK)
    {
        printk("the task didn't run\n");
    }
}
