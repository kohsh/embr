/**
 * @file task_cases.c
 * @brief What `task.h` promises.
 */

/* ==== Application Includes ================================================ */
#include "contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define STACK_BYTES 2048U
#define SOON_MS     2000U /**< Long, for a computer that is busy. */
#define TASKS       20U

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t   s_task;
static embrOsTaskRef_t   s_caller = NULL;
static volatile uint32_t s_seen   = 0U;
static embrOsStatus_t    s_status = EMBR_OS_OK; /**< Read after the join. */
static embrOsTaskInfo_t  s_list[TASKS];
static embrOsTaskWork_t  s_listWork[TASKS];
static size_t            s_listCount = 0U;
EMBR_OS_STACK(s_stack, STACK_BYTES);

/* ==== Static Function Implementations: Helpers ============================ */

static embrOsStatus_t
s_start
(
    embrOsTaskEntry_t entry,
    void             *pArg,
    uint8_t           priority
)
{
    s_caller                        = embrOsTaskSelf();
    const embrOsTaskConfig_t config = {
        .pName    = "contract",
        .entry    = entry,
        .pArg     = pArg,
        .priority = priority,
    };
    return embrOsTaskStart(&s_task, &config, s_stack, sizeof s_stack);
}

static void
s_count
(
    void *pArg
)
{
    uint32_t *pCount  = (uint32_t *)pArg;
    *pCount          += 1U;
}

static void
s_sleepLong
(
    void *pArg
)
{
    (void)pArg;
    (void)embrOsTaskSignal(s_caller, 1U);
    s_status = embrOsSleepMs(EMBR_OS_WAIT_FOREVER);
}

static void
s_waitLong
(
    void *pArg
)
{
    (void)pArg;
    (void)embrOsTaskSignal(s_caller, 1U);
    uint32_t bits = 7U;
    s_status      = embrOsTaskWaitSignal(1U, &bits, EMBR_OS_WAIT_FOREVER);
    s_seen        = bits;
}

/** @brief Asks before it waits, so that the request has come by then. */
static void
s_waitLate
(
    void *pArg
)
{
    (void)pArg;
    while (!embrOsTaskShouldStop())
    {
        embrOsTaskYield();
    }
    s_status = embrOsSleepMs(EMBR_OS_WAIT_FOREVER);
}

/* ==== Static Function Implementations: Start and End ====================== */

/** For the bug where a task's memory is still used after it is said to have ended. */
static void
s_memoryIsFreeAfterTheJoin
(
    void
)
{
    uint32_t count = 0U;
    for (uint32_t i = 0U; i < 200U; ++i)
    {
        const uint8_t priority =
            (i % 2U) != 0U ? EMBR_OS_PRIORITY_HIGH : EMBR_OS_PRIORITY_LOW;
        CONTRACT_STATUS(s_start(s_count, &count, priority), EMBR_OS_OK);
        CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
        CONTRACT_REQUIRE(count == i + 1U);
        // Whoever still uses it crashes the kernel.
        (void)memset(s_stack, 0xA5, sizeof s_stack);
        (void)memset(&s_task, 0xA5, sizeof s_task);
        (void)memset(&s_task, 0, sizeof s_task);
    }
}

static void
s_aJoinTimesOutAndLeavesNothing
(
    void
)
{
    CONTRACT_STATUS(
        s_start(s_sleepLong, NULL, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskWaitSignal(1U, NULL, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, 5U), EMBR_OS_TIMEOUT);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, EMBR_OS_NO_WAIT), EMBR_OS_TIMEOUT);
    CONTRACT_STATUS(
        s_start(s_sleepLong, NULL, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(embrOsTaskRequestStop(embrOsTaskRef(&s_task)), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_status == EMBR_OS_DELETED);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_INVALID);
    CONTRACT_REQUIRE(embrOsTaskRef(&s_task) == NULL);
}

static void
s_whatCantWorkIsRefused
(
    void
)
{
    uint32_t           count  = 0U;
    embrOsTaskConfig_t config = {
        .entry    = s_count,
        .pArg     = &count,
        .priority = EMBR_OS_PRIORITY_NORMAL,
    };
    CONTRACT_STATUS(
        embrOsTaskStart(NULL, &config, s_stack, sizeof s_stack), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, NULL, s_stack, sizeof s_stack), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, &config, NULL, sizeof s_stack), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, &config, s_stack, 64U), EMBR_OS_NO_MEMORY
    );
    config.priority = 200U;
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, &config, s_stack, sizeof s_stack),
        EMBR_OS_INVALID
    );
    config.priority = EMBR_OS_PRIORITY_NORMAL;
    config.core     = EMBR_OS_CORE(7);
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, &config, s_stack, sizeof s_stack),
        EMBR_OS_UNSUPPORTED
    );
    config.core  = EMBR_OS_ANY_CORE;
    config.entry = NULL;
    CONTRACT_STATUS(
        embrOsTaskStart(&s_task, &config, s_stack, sizeof s_stack),
        EMBR_OS_INVALID
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsTaskSignal(NULL, 1U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsTaskSignal(embrOsTaskSelf(), 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        embrOsTaskSignal(embrOsTaskSelf(), 1UL << 31U), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(embrOsTaskWaitSignal(0U, NULL, 0U), EMBR_OS_INVALID);
    CONTRACT_REQUIRE(count == 0U);
}

/* ==== Static Function Implementations: Stopping =========================== */

static void
s_aRequestToStopEndsAWait
(
    void
)
{
    CONTRACT_STATUS(
        s_start(s_waitLong, NULL, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskWaitSignal(1U, NULL, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsSleepMs(2U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskRequestStop(embrOsTaskRef(&s_task)), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_status == EMBR_OS_DELETED && s_seen == 0U);
}

/** For the bug where a request that comes before the wait is lost. */
static void
s_aRequestBeforeTheWaitCounts
(
    void
)
{
    for (uint32_t i = 0U; i < 50U; ++i)
    {
        CONTRACT_STATUS(
            s_start(s_waitLate, NULL, EMBR_OS_PRIORITY_LOW), EMBR_OS_OK
        );
        CONTRACT_STATUS(
            embrOsTaskRequestStop(embrOsTaskRef(&s_task)), EMBR_OS_OK
        );
        CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
        CONTRACT_REQUIRE(s_status == EMBR_OS_DELETED);
    }
    CONTRACT_REQUIRE(!embrOsTaskShouldStop());
}

/* ==== Static Function Implementations: Signals ============================ */

static void
s_signalFromInterrupt
(
    void *pCtx
)
{
    *(embrOsStatus_t *)pCtx = embrOsTaskSignal(s_caller, 0x40000000U);
}

static void
s_signalsStayUntilTaken
(
    void
)
{
    s_caller            = embrOsTaskSelf();
    uint32_t       bits = 0U;
    embrOsStatus_t sent = EMBR_OS_INVALID;
    CONTRACT_STATUS(embrOsTaskSignal(s_caller, 0x5U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskSignal(s_caller, 0x2U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskWaitSignal(0x8U, &bits, 3U), EMBR_OS_TIMEOUT);
    CONTRACT_REQUIRE(bits == 0U);
    CONTRACT_STATUS(embrOsTaskWaitSignal(0x6U, &bits, 0U), EMBR_OS_OK);
    CONTRACT_REQUIRE(bits == 0x6U);
    // A sleep in between takes none.
    CONTRACT_STATUS(embrOsSleepMs(2U), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskWaitSignal(EMBR_OS_SIGNALS_ALL, &bits, 0U), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(bits == 0x1U);
    embrOsContractInterrupt(s_signalFromInterrupt, &sent);
    CONTRACT_REQUIRE(sent == EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskWaitSignal(0x40000000U, &bits, SOON_MS), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        embrOsTaskWaitSignal(EMBR_OS_SIGNALS_ALL, &bits, 0U), EMBR_OS_TIMEOUT
    );
}

/** For the bug where signals to a sleeping task shorten its sleep. */
static void
s_signalWhileAsleep
(
    void *pArg
)
{
    (void)pArg;
    for (uint32_t i = 0U; i < 5U; ++i)
    {
        (void)embrOsTaskSignal(s_caller, (uint32_t)1U << i);
        (void)embrOsSleepMs(1U);
    }
}

static void
s_aSignalDoesntShortenASleep
(
    void
)
{
    CONTRACT_STATUS(
        s_start(s_signalWhileAsleep, NULL, EMBR_OS_PRIORITY_HIGH), EMBR_OS_OK
    );
    const uint64_t startUs = embrOsContractNowUs();
    CONTRACT_STATUS(embrOsSleepMs(30U), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsContractNowUs() - startUs >= 30000U);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    uint32_t bits = 0U;
    CONTRACT_STATUS(
        embrOsTaskWaitSignal(EMBR_OS_SIGNALS_ALL, &bits, 0U), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(bits == 0x1FU);
}

/** @brief Sends the signal back, until it is asked to stop. */
static void
s_echo
(
    void *pArg
)
{
    (void)pArg;
    while (embrOsTaskWaitSignal(1U, NULL, EMBR_OS_WAIT_FOREVER) == EMBR_OS_OK)
    {
        (void)embrOsTaskSignal(s_caller, 2U);
    }
}

static void
s_noSignalIsLostInTwoThousand
(
    void
)
{
    CONTRACT_STATUS(s_start(s_echo, NULL, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK);
    for (uint32_t i = 0U; i < 2000U; ++i)
    {
        CONTRACT_STATUS(
            embrOsTaskSignal(embrOsTaskRef(&s_task), 1U), EMBR_OS_OK
        );
        CONTRACT_STATUS(embrOsTaskWaitSignal(2U, NULL, SOON_MS), EMBR_OS_OK);
    }
    CONTRACT_STATUS(embrOsTaskRequestStop(embrOsTaskRef(&s_task)), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
}

/* ==== Static Function Implementations: Priority =========================== */

static void
s_theHigherPriorityRunsFirst
(
    void
)
{
    uint32_t count = 0U;
    CONTRACT_STATUS(s_start(s_count, &count, EMBR_OS_PRIORITY_LOW), EMBR_OS_OK);
    CONTRACT_REQUIRE(count == 0U);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(
        s_start(s_count, &count, EMBR_OS_PRIORITY_REALTIME), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(count == 2U);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
}

static void
s_prioritiesCanChange
(
    void
)
{
    embrOsTaskRef_t self = embrOsTaskSelf();
    const uint8_t   mine = embrOsTaskPriority(self);
    CONTRACT_STATUS(
        embrOsTaskSetPriority(self, EMBR_OS_PRIORITY_HIGH), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(embrOsTaskPriority(self) == EMBR_OS_PRIORITY_HIGH);
    CONTRACT_STATUS(embrOsTaskSetPriority(self, mine), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsTaskPriority(self) == mine);
    CONTRACT_STATUS(embrOsTaskSetPriority(self, 200U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsTaskSetPriority(NULL, 1U), EMBR_OS_INVALID);
}

/** @brief Uses half of its stack, and says what it has left. */
static void
s_useStack
(
    void *pArg
)
{
    volatile uint8_t used[STACK_BYTES / 2U];
    for (size_t i = 0U; i < sizeof used; ++i)
    {
        used[i] = (uint8_t)i;
    }
    *(uint32_t *)pArg = used[1];
    uint32_t left     = 0U;
    s_status          = embrOsTaskStackLeft(embrOsTaskSelf(), &left);
    s_seen            = left;
}

static void
s_theStackLeftIsInBytes
(
    void
)
{
    uint32_t         byte = 0U;
    embrOsHeapInfo_t heap;
    CONTRACT_STATUS(embrOsTaskStackLeft(NULL, &byte), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        s_start(s_useStack, &byte, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(byte == 1U);
    CONTRACT_REQUIRE(
        s_status == EMBR_OS_UNSUPPORTED ||
        (s_status == EMBR_OS_OK && s_seen > 0U && s_seen < STACK_BYTES / 2U)
    );
    const embrOsStatus_t status = embrOsHeapInfo(&heap);
    CONTRACT_REQUIRE(status == EMBR_OS_OK || status == EMBR_OS_UNSUPPORTED);
    CONTRACT_REQUIRE(
        heap.leastFreeBytes <= heap.freeBytes &&
        heap.largestFreeBlock <= heap.freeBytes
    );
}

/** @brief Where @p task is in s_list; NULL if it isn't. */
static const embrOsTaskInfo_t *
s_listed
(
    embrOsTaskRef_t task
)
{
    for (size_t i = 0U; i < s_listCount; ++i)
    {
        if (s_list[i].task == task)
        {
            return &s_list[i];
        }
    }
    return NULL;
}

/** @brief Works until it is asked to stop, without ever waiting. */
static void
s_work
(
    void *pArg
)
{
    (void)pArg;
    while (!embrOsTaskShouldStop())
    {
        s_seen = s_seen + 1U;
    }
}

static void
s_theListKnowsWhatATaskDoes
(
    void
)
{
    s_listCount = 0U;
    const embrOsStatus_t status =
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount);
    if (status == EMBR_OS_UNSUPPORTED)
    {
        CONTRACT_REQUIRE(s_listCount == 0U);
        return;
    }
    CONTRACT_REQUIRE(status == EMBR_OS_OK);
    const embrOsTaskRef_t   self  = embrOsTaskSelf();
    const embrOsTaskInfo_t *pSelf = s_listed(self);
    CONTRACT_REQUIRE(pSelf != NULL && pSelf->state == EMBR_OS_TASK_RUNNING);
    CONTRACT_REQUIRE(pSelf->priority == embrOsTaskPriority(self));

    CONTRACT_STATUS(
        s_start(s_sleepLong, NULL, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskWaitSignal(1U, NULL, SOON_MS), EMBR_OS_OK);
    embrOsContractUntilWaiting(1U);
    const embrOsTaskRef_t other = embrOsTaskRef(&s_task);
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    const embrOsTaskInfo_t *pOther = s_listed(other);
    CONTRACT_REQUIRE(pOther != NULL && pOther->state == EMBR_OS_TASK_WAITING);
    CONTRACT_REQUIRE(strcmp(pOther->name, "contract") == 0);
    CONTRACT_REQUIRE(pOther->priority == EMBR_OS_PRIORITY_NORMAL);
    CONTRACT_REQUIRE(pOther->stackLeftBytes > 0U);

    CONTRACT_STATUS(embrOsTaskRequestStop(other), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(s_listed(other) == NULL);

    size_t none = 0U;
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, 0U, &none), EMBR_OS_NO_MEMORY
    );
    CONTRACT_REQUIRE(none == 0U);
    none = 1U;
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, 0U, &none), EMBR_OS_INVALID
    );
}

static void
s_theListKnowsWhoHadTheTime
(
    void
)
{
    s_listCount = 0U;
    const bool bKnown =
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount) == EMBR_OS_OK &&
        s_list[0].cpuPermille != EMBR_OS_CPU_UNKNOWN;
#ifdef EMBR_OS_CPU_STATS
    CONTRACT_REQUIRE(bKnown);
#endif
    if (!bKnown)
    {
        return; // Not on this kernel
    }
    CONTRACT_STATUS(s_start(s_work, NULL, EMBR_OS_PRIORITY_LOW), EMBR_OS_OK);
    const embrOsTaskRef_t other = embrOsTaskRef(&s_task);
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    // It has all the time while this one sleeps, and none while this one works.
    CONTRACT_STATUS(embrOsSleepMs(100U), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    const embrOsTaskInfo_t *pOther = s_listed(other);
    CONTRACT_REQUIRE(pOther != NULL && pOther->cpuPermille > 900U);
    CONTRACT_REQUIRE(s_listed(embrOsTaskSelf())->cpuPermille < 100U);
    CONTRACT_STATUS(embrOsTaskRequestStop(other), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    const uint64_t start = embrOsContractNowUs();
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    while (embrOsContractNowUs() - start < 50000U)
    {
    }
    CONTRACT_STATUS(
        embrOsTaskList(s_list, s_listWork, TASKS, &s_listCount), EMBR_OS_OK
    );
    CONTRACT_REQUIRE(s_listed(embrOsTaskSelf())->cpuPermille > 900U);
}

/** @brief Counts on, without waiting, until it is asked to stop. */
static void
s_countOn
(
    void *pArg
)
{
    volatile uint32_t *pCount = (volatile uint32_t *)pArg;
    while (!embrOsTaskShouldStop())
    {
        // Mostly work of its own: both cores share the kernel, and wait for each other there.
        for (uint32_t i = 0U; i < 1000U; ++i)
        {
            *pCount = *pCount + 1U;
        }
    }
}

/** @brief A task that counts on @p core, below everything that this file starts otherwise. */
static embrOsStatus_t
s_startCounting
(
    embrOsTaskObj_t   *pTask,
    uint8_t           *pStack,
    volatile uint32_t *pCount,
    uint8_t            core
)
{
    const embrOsTaskConfig_t config = {
        .pName    = "count",
        .entry    = s_countOn,
        .pArg     = (void *)(uintptr_t)pCount,
        .priority = EMBR_OS_PRIORITY_LOW,
        .core     = core,
    };
    *pCount = 0U;
    return embrOsTaskStart(pTask, &config, pStack, STACK_BYTES);
}

/** @brief How many cores tasks may run on: the second one takes a task, or isn't there.
 *         0 if that went wrong. */
static uint32_t
s_coreCount
(
    void
)
{
    static volatile uint32_t sUnused;
    const embrOsStatus_t     status =
        s_startCounting(&s_task, s_stack, &sUnused, EMBR_OS_CORE(1));
    if (status == EMBR_OS_UNSUPPORTED)
    {
        return 1U;
    }
    const bool isDone =
        status == EMBR_OS_OK &&
        embrOsTaskRequestStop(embrOsTaskRef(&s_task)) == EMBR_OS_OK &&
        embrOsTaskJoin(&s_task, SOON_MS) == EMBR_OS_OK;
    return isDone ? 2U : 0U;
}

static void
s_idleTimeIsNoLongerThanTheTimeThatPasses
(
    void
)
{
    embrOsIdleInfo_t before;
    embrOsIdleInfo_t after;
    const uint32_t   cores = s_coreCount();
    CONTRACT_REQUIRE(cores > 0U);
    CONTRACT_STATUS(embrOsIdleInfo(NULL), EMBR_OS_INVALID);
    const embrOsStatus_t status = embrOsIdleInfo(&before);
#ifdef EMBR_OS_CPU_STATS
    CONTRACT_REQUIRE(status == EMBR_OS_OK);
#endif
    if (status != EMBR_OS_OK)
    {
        CONTRACT_REQUIRE(status == EMBR_OS_UNSUPPORTED && before.wakeUps == 0U);
        return;
    }
    const uint64_t start = embrOsContractNowUs();
    CONTRACT_STATUS(embrOsSleepMs(100U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsIdleInfo(&after), EMBR_OS_OK);
    const uint64_t passed = embrOsContractNowUs() - start;
    CONTRACT_REQUIRE(after.wakeUps != before.wakeUps);
    if (after.asleepUs != EMBR_OS_ASLEEP_UNKNOWN)
    {
        // The cores together. Two clocks: a little more for that.
        CONTRACT_REQUIRE(
            after.asleepUs - before.asleepUs <= (passed + 1000U) * cores
        );
        CONTRACT_REQUIRE(after.asleepUs - before.asleepUs > passed / 2U);
    }
}

static void
s_twoCoresWorkAtOnce
(
    void
)
{
    static embrOsTaskObj_t   sSecond;
    static volatile uint32_t sCounts[2];
    EMBR_OS_STACK(sSecondStack, STACK_BYTES);

    const embrOsStatus_t status =
        s_startCounting(&sSecond, sSecondStack, &sCounts[1], EMBR_OS_CORE(1));
    if (status == EMBR_OS_UNSUPPORTED)
    {
        return; // There is one core
    }
    CONTRACT_REQUIRE(status == EMBR_OS_OK);
    CONTRACT_STATUS(embrOsSleepMs(50U), EMBR_OS_OK);
    const uint32_t alone = sCounts[1];
    CONTRACT_STATUS(
        s_startCounting(&s_task, s_stack, &sCounts[0], EMBR_OS_CORE(0)),
        EMBR_OS_OK
    );
    const uint32_t before = sCounts[1];
    CONTRACT_STATUS(embrOsSleepMs(50U), EMBR_OS_OK);
    const uint32_t first  = sCounts[0];
    const uint32_t second = sCounts[1] - before;
    CONTRACT_STATUS(embrOsTaskRequestStop(embrOsTaskRef(&s_task)), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskRequestStop(embrOsTaskRef(&sSecond)), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&sSecond, SOON_MS), EMBR_OS_OK);
    // On one core each would get half as far.
    CONTRACT_REQUIRE(alone > 0U);
    CONTRACT_REQUIRE(second > (alone / 4U) * 3U);
    CONTRACT_REQUIRE(first > (alone / 4U) * 3U);
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsContractTaskCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"MemoryIsFreeAfterTheJoin", s_memoryIsFreeAfterTheJoin, false},
        {
            "AJoinTimesOutAndLeavesNothing",
            s_aJoinTimesOutAndLeavesNothing,
            false,
        },
        {"WhatCantWorkIsRefused", s_whatCantWorkIsRefused, false},
        {"ARequestToStopEndsAWait", s_aRequestToStopEndsAWait, false},
        {"ARequestBeforeTheWaitCounts", s_aRequestBeforeTheWaitCounts, false},
        {"SignalsStayUntilTaken", s_signalsStayUntilTaken, false},
        {"ASignalDoesntShortenASleep", s_aSignalDoesntShortenASleep, false},
        {"NoSignalIsLostInTwoThousand", s_noSignalIsLostInTwoThousand, false},
        {"TheHigherPriorityRunsFirst", s_theHigherPriorityRunsFirst, true},
        {"PrioritiesCanChange", s_prioritiesCanChange, false},
        {"TheStackLeftIsInBytes", s_theStackLeftIsInBytes, false},
        {"TwoCoresWorkAtOnce", s_twoCoresWorkAtOnce, false},
        {"TheListKnowsWhatATaskDoes", s_theListKnowsWhatATaskDoes, false},
        {"TheListKnowsWhoHadTheTime", s_theListKnowsWhoHadTheTime, false},
        {
            "IdleTimeIsNoLongerThanTheTimeThatPasses",
            s_idleTimeIsNoLongerThanTheTimeThatPasses,
            false,
        },
    };
    *pCount = sizeof kCases / sizeof kCases[0];
    return kCases;
}
