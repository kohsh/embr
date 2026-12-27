/**
 * @file object_cases.c
 * @brief What `semaphore.h`, `event.h` and `queue.h` promise.
 */

/* ==== Application Includes ================================================ */
#include "contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Constants =========================================================== */

#define TASKS       3U
#define STACK_BYTES 2048U
#define SOON_MS     5000U
#define ROUNDS      400U
#define SLOTS       3U
#define SENDERS 2U /**< Tasks that send at once; an interrupt is one more. */

/* ==== Static Variables ==================================================== */

EMBR_OS_QUEUE_TYPE(
    numbers,
    uint32_t,
    SLOTS
)

static embrOsTaskObj_t   s_tasks[TASKS];
static embrOsTaskRef_t   s_caller = NULL;
static embrOsSemaphore_t s_sem;
static embrOsEvent_t     s_event;
static numbers_t         s_queue;
static uint32_t s_results[TASKS]; /**< Each task's own; read after the join. */
static embrOsStatus_t s_statuses[TASKS];
static uint32_t s_ordered = 0U; /**< Under the kernel: only one task runs it. */
static embrOsSpinLock_t        s_orderLock;
static EMBR_OS_ALIGNED uint8_t s_stacks[TASKS][STACK_BYTES];

/* ==== Static Function Implementations: Helpers ============================ */

static embrOsStatus_t
s_start
(
    uint32_t          index,
    embrOsTaskEntry_t entry,
    uint8_t           priority
)
{
    s_caller                        = embrOsTaskSelf();
    const embrOsTaskConfig_t config = {
        .pName    = "object",
        .entry    = entry,
        .pArg     = &s_results[index],
        .priority = priority,
    };
    return embrOsTaskStart(
        &s_tasks[index], &config, s_stacks[index], STACK_BYTES
    );
}

/** @brief Starts it, and returns once it waits, as those of the indexes before still do. */
static embrOsStatus_t
s_startWaiting
(
    uint32_t          index,
    embrOsTaskEntry_t entry,
    uint8_t           priority
)
{
    embrOsStatus_t status = s_start(index, entry, priority);
    if (status == EMBR_OS_OK)
    {
        status = embrOsTaskWaitSignal(1U, NULL, SOON_MS);
    }
    embrOsContractUntilWaiting(index + 1U);
    return status;
}

static uint32_t
s_indexOf
(
    const void *pArg
)
{
    return (uint32_t)((const uint32_t *)pArg - s_results);
}

static uint32_t
s_nextInOrder
(
    void
)
{
    const embrOsSpinState_t state = embrOsSpinLockTake(&s_orderLock);
    const uint32_t          mine  = ++s_ordered;
    embrOsSpinLockGive(&s_orderLock, state);
    return mine;
}

/* ==== Static Function Implementations: Semaphores ========================= */

static void
s_giveFromInterrupt
(
    void *pCtx
)
{
    (void)pCtx;
    (void)embrOsSemaphoreGive(&s_sem);
}

static void
s_takeFromInterrupt
(
    void *pCtx
)
{
    embrOsStatus_t *pStatus = (embrOsStatus_t *)pCtx;
    pStatus[0]              = embrOsSemaphoreTake(&s_sem, EMBR_OS_NO_WAIT);
    pStatus[1]              = embrOsSemaphoreTake(&s_sem, 1U);
}

static void
s_semaphoresCount
(
    void
)
{
    embrOsSemaphore_t never = {0};
    CONTRACT_STATUS(embrOsSemaphoreGive(&never), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsSemaphoreTake(&never, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 1U, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 3U, 2U), EMBR_OS_INVALID);

    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 1U, 2U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_FULL);
    CONTRACT_REQUIRE(embrOsSemaphoreCount(&s_sem) == 2U);
    embrOsStatus_t inInterrupt[2] = {EMBR_OS_INVALID, EMBR_OS_INVALID};
    embrOsContractInterrupt(s_takeFromInterrupt, inInterrupt);
    CONTRACT_REQUIRE(
        inInterrupt[0] == EMBR_OS_OK && inInterrupt[1] == EMBR_OS_CONTEXT
    );
    CONTRACT_STATUS(embrOsSemaphoreTake(&s_sem, SOON_MS), EMBR_OS_OK);
    const uint64_t startUs = embrOsContractNowUs();
    CONTRACT_STATUS(embrOsSemaphoreTake(&s_sem, 5U), EMBR_OS_TIMEOUT);
    CONTRACT_REQUIRE(embrOsContractNowUs() - startUs >= 5000U);
    CONTRACT_STATUS(
        embrOsSemaphoreTake(&s_sem, EMBR_OS_NO_WAIT), EMBR_OS_TIMEOUT
    );
    embrOsContractInterrupt(s_giveFromInterrupt, NULL);
    CONTRACT_STATUS(embrOsSemaphoreTake(&s_sem, SOON_MS), EMBR_OS_OK);
}

static void
s_takeInTurn
(
    void *pArg
)
{
    const uint32_t index = s_indexOf(pArg);
    (void)embrOsTaskSignal(s_caller, 1U);
    s_statuses[index] = embrOsSemaphoreTake(&s_sem, EMBR_OS_WAIT_FOREVER);
    s_results[index]  = s_nextInOrder();
    (void)embrOsTaskSignal(s_caller, 2U);
}

static void
s_theMostImportantTakesFirst
(
    void
)
{
    static const uint8_t kPriorities[TASKS] = {
        EMBR_OS_PRIORITY_LOW,
        EMBR_OS_PRIORITY_REALTIME,
        EMBR_OS_PRIORITY_HIGH,
    };
    embrOsSpinLockInit(&s_orderLock);
    s_ordered = 0U;
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 0U, 3U), EMBR_OS_OK);
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_startWaiting(i, s_takeInTurn, kPriorities[i]), EMBR_OS_OK
        );
    }
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_OK);
        CONTRACT_REQUIRE(
            embrOsSemaphoreCount(&s_sem) == 0U
        ); // Straight to the task
        CONTRACT_STATUS(embrOsTaskWaitSignal(2U, NULL, SOON_MS), EMBR_OS_OK);
    }
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], SOON_MS), EMBR_OS_OK);
        CONTRACT_REQUIRE(s_statuses[i] == EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(
        s_results[1] == 1U && s_results[2] == 2U && s_results[0] == 3U
    );
}

/** For the bug where a more important task only runs at the next tick. */
static void
s_aGiveSwitchesAtOnce
(
    void
)
{
    embrOsSpinLockInit(&s_orderLock);
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 0U, 1U), EMBR_OS_OK);
    for (uint32_t i = 0U; i < 2U; ++i)
    {
        s_ordered = 0U;
        CONTRACT_STATUS(
            s_startWaiting(0U, s_takeInTurn, EMBR_OS_PRIORITY_REALTIME),
            EMBR_OS_OK
        );
        if (i == 0U)
        {
            CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_OK);
        }
        else
        {
            embrOsContractInterrupt(s_giveFromInterrupt, NULL);
        }
        CONTRACT_REQUIRE(s_nextInOrder() == 2U);
        CONTRACT_STATUS(embrOsTaskWaitSignal(2U, NULL, SOON_MS), EMBR_OS_OK);
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    }
}

static void
s_aRequestToStopEndsATake
(
    void
)
{
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 0U, 1U), EMBR_OS_OK);
    CONTRACT_STATUS(
        s_startWaiting(0U, s_takeInTurn, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        embrOsTaskRequestStop(embrOsTaskRef(&s_tasks[0])), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_statuses[0] == EMBR_OS_DELETED);
    // It isn't in line any more.
    CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsSemaphoreCount(&s_sem) == 1U);
}

/** @brief Takes with the shortest timeout there is, until it is asked to stop. */
static void
s_takeImpatiently
(
    void *pArg
)
{
    uint32_t      *pTaken = (uint32_t *)pArg;
    embrOsStatus_t status = EMBR_OS_OK;
    *pTaken               = 0U;
    while (status != EMBR_OS_DELETED)
    {
        status   = embrOsSemaphoreTake(&s_sem, 1U);
        *pTaken += status == EMBR_OS_OK ? 1U : 0U;
    }
}

/** For the bug where a take times out just as it is served, and what it got is lost. */
static void
s_noneIsLostBetweenTimeouts
(
    void
)
{
    CONTRACT_STATUS(embrOsSemaphoreInit(&s_sem, 0U, 100000U), EMBR_OS_OK);
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_start(
                i, s_takeImpatiently, (uint8_t)(EMBR_OS_PRIORITY_NORMAL + i)
            ),
            EMBR_OS_OK
        );
    }
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        embrOsContractInterrupt(s_giveFromInterrupt, NULL);
        CONTRACT_STATUS(embrOsSemaphoreGive(&s_sem), EMBR_OS_OK);
        if ((i % 4U) == 0U)
        {
            CONTRACT_STATUS(embrOsSleepMs(1U), EMBR_OS_OK);
        }
    }
    uint32_t taken = 0U;
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            embrOsTaskRequestStop(embrOsTaskRef(&s_tasks[i])), EMBR_OS_OK
        );
    }
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], SOON_MS), EMBR_OS_OK);
        taken += s_results[i];
    }
    CONTRACT_REQUIRE(taken + embrOsSemaphoreCount(&s_sem) == 2U * ROUNDS);
}

/* ==== Static Function Implementations: Events ============================= */

static void
s_setFromInterrupt
(
    void *pCtx
)
{
    (void)embrOsEventSet(&s_event, *(const uint32_t *)pCtx);
}

static void
s_flagsAreSeenAndCleared
(
    void
)
{
    uint32_t      seen  = 7U;
    embrOsEvent_t never = {0};
    CONTRACT_STATUS(embrOsEventSet(&never, 1U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsEventInit(&s_event), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsEventWait(&s_event, 0U, 0U, &seen, 0U), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(
        embrOsEventWait(&s_event, 1U, EMBR_OS_EVENT_ANY, &seen, 3U),
        EMBR_OS_TIMEOUT
    );
    CONTRACT_REQUIRE(seen == 0U);
    CONTRACT_STATUS(embrOsEventSet(&s_event, 0x80000005U), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsEventWait(&s_event, 0x3U, EMBR_OS_EVENT_ALL, &seen, 0U),
        EMBR_OS_TIMEOUT
    );
    CONTRACT_STATUS(
        embrOsEventWait(&s_event, 0x3U, EMBR_OS_EVENT_ANY, &seen, 0U),
        EMBR_OS_OK
    );
    CONTRACT_REQUIRE(
        seen == 0x80000005U && embrOsEventGet(&s_event) == 0x80000005U
    );
    const uint32_t more = 0x2U;
    embrOsContractInterrupt(s_setFromInterrupt, (void *)(uintptr_t)&more);
    // Set when the interrupt is over, and not some time later.
    CONTRACT_STATUS(
        embrOsEventWait(
            &s_event, 0x3U, EMBR_OS_EVENT_ALL | EMBR_OS_EVENT_CLEAR, &seen, 0U
        ),
        EMBR_OS_OK
    );
    CONTRACT_REQUIRE(
        seen == 0x80000007U && embrOsEventGet(&s_event) == 0x80000004U
    );
    CONTRACT_STATUS(embrOsEventClear(&s_event, 0x4U), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsEventGet(&s_event) == 0x80000000U);
}

static void
s_waitForFlags
(
    void *pArg
)
{
    static const uint32_t kFlags[TASKS]   = {0x1U, 0x3U, 0x4U};
    static const uint32_t kOptions[TASKS] = {
        EMBR_OS_EVENT_ANY | EMBR_OS_EVENT_CLEAR,
        EMBR_OS_EVENT_ALL | EMBR_OS_EVENT_CLEAR,
        EMBR_OS_EVENT_ANY,
    };
    const uint32_t index = s_indexOf(pArg);
    (void)embrOsTaskSignal(s_caller, 1U);
    s_statuses[index] = embrOsEventWait(
        &s_event, kFlags[index], kOptions[index], &s_results[index], SOON_MS
    );
}

/** For the bug where the first task to wake clears what the next one waits for. */
static void
s_allThatWaitSeeTheSame
(
    void
)
{
    CONTRACT_STATUS(embrOsEventInit(&s_event), EMBR_OS_OK);
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_startWaiting(
                i, s_waitForFlags, (uint8_t)(EMBR_OS_PRIORITY_HIGH - i)
            ),
            EMBR_OS_OK
        );
    }
    const uint32_t both = 0x3U;
    embrOsContractInterrupt(s_setFromInterrupt, (void *)(uintptr_t)&both);
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[1], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_results[0] == 0x3U && s_results[1] == 0x3U);
    CONTRACT_REQUIRE(embrOsEventGet(&s_event) == 0U);
    CONTRACT_STATUS(
        embrOsTaskJoin(&s_tasks[2], EMBR_OS_NO_WAIT), EMBR_OS_TIMEOUT
    );
    CONTRACT_STATUS(embrOsEventSet(&s_event, 0x4U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[2], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_results[2] == 0x4U && embrOsEventGet(&s_event) == 0x4U);
}

/* ==== Static Function Implementations: Queues ============================= */

static void
s_queuesKeepTheOrder
(
    void
)
{
    embrOsQueueObj_t never = {0};
    uint32_t         value = 0U;
    CONTRACT_STATUS(embrOsQueueSend(&never, &value, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsQueueReceive(&never, &value, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsQueueInit(&never, &value, 0U, 1U), EMBR_OS_INVALID);

    CONTRACT_STATUS(numbersInit(&s_queue), EMBR_OS_OK);
    CONTRACT_STATUS(numbersReceive(&s_queue, &value, 0U), EMBR_OS_EMPTY);
    CONTRACT_STATUS(embrOsQueuePeek(&s_queue.queue, &value), EMBR_OS_EMPTY);
    // Several times round, so that it wraps at each place.
    for (uint32_t i = 10U; i < 50U; i += 10U)
    {
        const uint32_t second = i + 1U;
        const uint32_t third  = i + 2U;
        CONTRACT_STATUS(numbersSend(&s_queue, &second, 0U), EMBR_OS_OK);
        CONTRACT_STATUS(
            embrOsQueueSendFirst(&s_queue.queue, &i, 0U), EMBR_OS_OK
        );
        CONTRACT_STATUS(numbersSend(&s_queue, &third, 0U), EMBR_OS_OK);
        CONTRACT_STATUS(numbersSend(&s_queue, &third, 0U), EMBR_OS_FULL);
        CONTRACT_STATUS(numbersSend(&s_queue, &third, 3U), EMBR_OS_TIMEOUT);
        CONTRACT_REQUIRE(embrOsQueueRoom(&s_queue.queue) == 0U);
        CONTRACT_STATUS(embrOsQueuePeek(&s_queue.queue, &value), EMBR_OS_OK);
        CONTRACT_REQUIRE(
            value == i && embrOsQueueCount(&s_queue.queue) == SLOTS
        );
        for (uint32_t j = 0U; j < SLOTS; ++j)
        {
            CONTRACT_STATUS(numbersReceive(&s_queue, &value, 0U), EMBR_OS_OK);
            CONTRACT_REQUIRE(value == i + j);
        }
        CONTRACT_STATUS(numbersReceive(&s_queue, &value, 3U), EMBR_OS_TIMEOUT);
        // One more in and out, to begin at the next slot.
        CONTRACT_STATUS(numbersSend(&s_queue, &i, 0U), EMBR_OS_OK);
        CONTRACT_STATUS(numbersReceive(&s_queue, &value, 0U), EMBR_OS_OK);
    }
}

static void
s_aQueueOfOneHasTheLatest
(
    void
)
{
    embrOsQueueObj_t latest;
    uint32_t         memory = 0U;
    uint32_t         value  = 0U;
    CONTRACT_STATUS(
        embrOsQueueInit(&latest, &memory, sizeof memory, 1U), EMBR_OS_OK
    );
    for (uint32_t i = 1U; i < 4U; ++i)
    {
        CONTRACT_STATUS(embrOsQueueOverwrite(&latest, &i), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(embrOsQueueCount(&latest) == 1U);
    CONTRACT_STATUS(embrOsQueueReceive(&latest, &value, 0U), EMBR_OS_OK);
    CONTRACT_REQUIRE(value == 3U);
    CONTRACT_STATUS(numbersInit(&s_queue), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsQueueOverwrite(&s_queue.queue, &value), EMBR_OS_INVALID
    );
}

static void
s_sendOne
(
    void *pArg
)
{
    const uint32_t index = s_indexOf(pArg);
    const uint32_t value = 100U + index;
    (void)embrOsTaskSignal(s_caller, 1U);
    s_statuses[index] = numbersSend(&s_queue, &value, EMBR_OS_WAIT_FOREVER);
}

static void
s_roomGoesToThoseThatWait
(
    void
)
{
    uint32_t value = 0U;
    CONTRACT_STATUS(numbersInit(&s_queue), EMBR_OS_OK);
    for (uint32_t i = 0U; i < SLOTS; ++i)
    {
        CONTRACT_STATUS(numbersSend(&s_queue, &i, 0U), EMBR_OS_OK);
    }
    CONTRACT_STATUS(
        s_startWaiting(0U, s_sendOne, EMBR_OS_PRIORITY_LOW), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        s_startWaiting(1U, s_sendOne, EMBR_OS_PRIORITY_HIGH), EMBR_OS_OK
    );
    CONTRACT_STATUS(numbersReceive(&s_queue, &value, 0U), EMBR_OS_OK);
    CONTRACT_REQUIRE(value == 0U && embrOsQueueCount(&s_queue.queue) == SLOTS);
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[1], SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTaskJoin(&s_tasks[0], EMBR_OS_NO_WAIT), EMBR_OS_TIMEOUT
    );
    CONTRACT_STATUS(embrOsQueueReset(&s_queue.queue), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(
        s_statuses[0] == EMBR_OS_OK && s_statuses[1] == EMBR_OS_OK
    );
    CONTRACT_STATUS(numbersReceive(&s_queue, &value, 0U), EMBR_OS_OK);
    CONTRACT_REQUIRE(value == 100U && embrOsQueueCount(&s_queue.queue) == 0U);
}

/** @brief Sends ROUNDS numbers, each until it is taken, with the shortest timeout. */
static void
s_sendImpatiently
(
    void *pArg
)
{
    const uint32_t index = s_indexOf(pArg);
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        const uint32_t value  = (index << 16U) | i;
        embrOsStatus_t status = EMBR_OS_TIMEOUT;
        while (status == EMBR_OS_TIMEOUT)
        {
            status = numbersSend(&s_queue, &value, 1U);
        }
        if (status != EMBR_OS_OK)
        {
            return;
        }
    }
}

static void
s_sendFromInterrupt
(
    void *pCtx
)
{
    uint32_t *pSent = (uint32_t *)pCtx;
    // 16 bits, which start over: a fast computer gets here more often than that.
    const uint32_t value = (SENDERS << 16U) | (*pSent & 0xFFFFU);
    if (numbersSend(&s_queue, &value, EMBR_OS_NO_WAIT) == EMBR_OS_OK)
    {
        ++*pSent;
    }
}

/** For the bug where an item is lost, or comes twice, when a wait ends as it is served. */
static void
s_eachItemArrivesOnce
(
    void
)
{
    uint32_t next[SENDERS] = {0U};
    uint32_t sent          = 0U;
    uint32_t fromInterrupt = 0U;
    CONTRACT_STATUS(numbersInit(&s_queue), EMBR_OS_OK);
    for (uint32_t i = 0U; i < SENDERS; ++i)
    {
        CONTRACT_STATUS(
            s_start(
                i, s_sendImpatiently, (uint8_t)(EMBR_OS_PRIORITY_LOW + (2U * i))
            ),
            EMBR_OS_OK
        );
    }
    uint32_t missing = SENDERS * ROUNDS;
    for (uint32_t turn = 0U; missing > 0U; ++turn)
    {
        if ((turn % 4U) ==
            0U) // More often, and the less important sender never runs
        {
            embrOsContractInterrupt(s_sendFromInterrupt, &sent);
        }
        uint32_t             value = 0U;
        const embrOsStatus_t status =
            numbersReceive(&s_queue, &value, turn % 2U);
        if (status != EMBR_OS_OK)
        {
            CONTRACT_REQUIRE(turn < 1000000U);
            continue;
        }
        const uint32_t from = value >> 16U;
        if (from == SENDERS)
        {
            CONTRACT_REQUIRE((value & 0xFFFFU) == (fromInterrupt & 0xFFFFU));
            ++fromInterrupt;
            continue;
        }
        CONTRACT_REQUIRE(from < SENDERS && (value & 0xFFFFU) == next[from]);
        ++next[from];
        --missing;
    }
    for (uint32_t i = 0U; i < SENDERS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], SOON_MS), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(sent - fromInterrupt == embrOsQueueCount(&s_queue.queue));
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsContractObjectCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"SemaphoresCount", s_semaphoresCount, false},
        {"TheMostImportantTakesFirst", s_theMostImportantTakesFirst, false},
        {"AGiveSwitchesAtOnce", s_aGiveSwitchesAtOnce, true},
        {"ARequestToStopEndsATake", s_aRequestToStopEndsATake, false},
        {"NoneIsLostBetweenTimeouts", s_noneIsLostBetweenTimeouts, false},
        {"FlagsAreSeenAndCleared", s_flagsAreSeenAndCleared, false},
        {"AllThatWaitSeeTheSame", s_allThatWaitSeeTheSame, false},
        {"QueuesKeepTheOrder", s_queuesKeepTheOrder, false},
        {"AQueueOfOneHasTheLatest", s_aQueueOfOneHasTheLatest, false},
        {"RoomGoesToThoseThatWait", s_roomGoesToThoseThatWait, false},
        {"EachItemArrivesOnce", s_eachItemArrivesOnce, false},
    };
    *pCount = sizeof kCases / sizeof kCases[0];
    return kCases;
}
