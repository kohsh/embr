/**
 * @file later_cases.c
 * @brief What `stream.h`, `pool.h`, `work.h` and `timer.h` promise.
 */

/* ==== Application Includes ================================================ */
#include "contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Constants =========================================================== */

#define STACK_BYTES 2048U
#define SOON_MS     5000U
#define BLOCK_BYTES 20U
#define BLOCKS      4U
#define TOTAL       6000U /**< Bytes through the stream. */
#define MESSAGES    300U

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t   s_task;
static embrOsTaskRef_t   s_caller = NULL;
static embrOsStream_t    s_stream;
static uint8_t           s_buffer[37]; /**< Odd, so that it wraps everywhere. */
static embrOsPool_t      s_pool;
static embrOsWorkQueue_t s_queue;
static embrOsSpinLock_t  s_lock;
static uint32_t          s_count  = 0U;         /**< Under s_lock. */
static embrOsStatus_t    s_status = EMBR_OS_OK; /**< Read after the join. */
static embrOsWork_t      s_again;
static embrOsTimer_t     s_timer;
EMBR_OS_STACK(s_stack, STACK_BYTES);
EMBR_OS_STACK(s_queueStack, STACK_BYTES);
EMBR_OS_POOL_MEMORY(s_blocks, BLOCK_BYTES, BLOCKS);

/* ==== Static Function Implementations: Helpers ============================ */

static embrOsStatus_t
s_start
(
    embrOsTaskEntry_t entry,
    uint8_t           priority
)
{
    s_caller                        = embrOsTaskSelf();
    const embrOsTaskConfig_t config = {
        .pName    = "later",
        .entry    = entry,
        .priority = priority,
    };
    return embrOsTaskStart(&s_task, &config, s_stack, sizeof s_stack);
}

static embrOsStatus_t
s_startQueue
(
    void
)
{
    embrOsSpinLockInit(&s_lock);
    s_count                         = 0U;
    s_caller                        = embrOsTaskSelf();
    const embrOsTaskConfig_t config = {
        .pName    = "work",
        .priority = EMBR_OS_PRIORITY_HIGH,
    };
    return embrOsWorkQueueStart(
        &s_queue, &config, s_queueStack, sizeof s_queueStack
    );
}

static uint32_t
s_counted
(
    void
)
{
    const embrOsSpinState_t state = embrOsSpinLockTake(&s_lock);
    const uint32_t          count = s_count;
    embrOsSpinLockGive(&s_lock, state);
    return count;
}

/** @brief Until there are @p count, for a while: a computer may be busy. */
static bool
s_awaitCount
(
    uint32_t count
)
{
    const embrOsDeadline_t end = embrOsDeadlineIn(SOON_MS);
    while (s_counted() < count && !embrOsDeadlineIsOver(end))
    {
        if (embrOsSleepMs(1U) != EMBR_OS_OK)
        {
            return false;
        }
    }
    return s_counted() >= count;
}

static void
s_countOne
(
    void *pCtx
)
{
    (void)pCtx;
    const embrOsSpinState_t state = embrOsSpinLockTake(&s_lock);
    ++s_count;
    embrOsSpinLockGive(&s_lock, state);
}

/* ==== Static Function Implementations: Streams ============================ */

static uint8_t
s_byteAt
(
    uint32_t index
)
{
    return (uint8_t)((index * 31U) ^ (index >> 8U));
}

static void
s_writeAll
(
    void *pArg
)
{
    (void)pArg;
    uint8_t  part[53];
    uint32_t at = 0U;
    s_status    = EMBR_OS_OK;
    while (at < TOTAL && s_status == EMBR_OS_OK)
    {
        uint32_t len = 1U + (at % sizeof part);
        len          = len < TOTAL - at ? len : TOTAL - at;
        for (uint32_t i = 0U; i < len; ++i)
        {
            part[i] = s_byteAt(at + i);
        }
        uint32_t sent = 0U;
        s_status      = embrOsStreamWrite(&s_stream, part, len, &sent, SOON_MS);
        at += sent;
    }
}

static void
s_streamsKeepEachByte
(
    void
)
{
    uint8_t  data[41];
    uint32_t got = 7U;
    CONTRACT_STATUS(embrOsStreamInit(&s_stream, s_buffer, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        embrOsStreamInit(&s_stream, s_buffer, sizeof s_buffer), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        embrOsStreamRead(&s_stream, data, 1U, &got, 0U), EMBR_OS_EMPTY
    );
    CONTRACT_REQUIRE(got == 0U);
    CONTRACT_STATUS(
        embrOsStreamRead(&s_stream, data, 1U, &got, 3U), EMBR_OS_TIMEOUT
    );
    CONTRACT_STATUS(
        embrOsStreamWrite(&s_stream, data, sizeof data, &got, 3U),
        EMBR_OS_TIMEOUT
    );
    CONTRACT_REQUIRE(got == sizeof s_buffer);
    CONTRACT_REQUIRE(embrOsStreamCount(&s_stream) == sizeof s_buffer);

    CONTRACT_STATUS(
        embrOsStreamInit(&s_stream, s_buffer, sizeof s_buffer), EMBR_OS_OK
    );
    CONTRACT_STATUS(s_start(s_writeAll, EMBR_OS_PRIORITY_HIGH), EMBR_OS_OK);
    uint32_t at = 0U;
    while (at < TOTAL)
    {
        CONTRACT_STATUS(
            embrOsStreamRead(
                &s_stream, data, 1U + (at % sizeof data), &got, SOON_MS
            ),
            EMBR_OS_OK
        );
        CONTRACT_REQUIRE(got > 0U);
        for (uint32_t i = 0U; i < got; ++i)
        {
            CONTRACT_REQUIRE(data[i] == s_byteAt(at + i));
        }
        at += got;
    }
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(
        s_status == EMBR_OS_OK && embrOsStreamCount(&s_stream) == 0U
    );
}

static void
s_sendMessages
(
    void *pArg
)
{
    (void)pArg;
    uint8_t message[30];
    s_status = EMBR_OS_OK;
    for (uint32_t i = 0U; i < MESSAGES && s_status == EMBR_OS_OK; ++i)
    {
        const uint32_t len = i % (sizeof message + 1U);
        (void)memset(message, (int)(i & 0xFFU), sizeof message);
        s_status = embrOsMessageSend(&s_stream, message, len, SOON_MS);
    }
}

static void
s_messagesComeWhole
(
    void
)
{
    uint8_t  data[30];
    uint32_t len = 0U;
    CONTRACT_STATUS(
        embrOsStreamInit(&s_stream, s_buffer, sizeof s_buffer), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        embrOsMessageSend(&s_stream, data, 36U, 0U), EMBR_OS_INVALID
    );
    (void)memset(data, 0x55, sizeof data);
    CONTRACT_STATUS(embrOsMessageSend(&s_stream, data, 20U, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMessageSend(&s_stream, data, 20U, 0U), EMBR_OS_FULL);
    CONTRACT_STATUS(
        embrOsMessageReceive(&s_stream, data, 19U, &len, 0U), EMBR_OS_NO_MEMORY
    );
    CONTRACT_REQUIRE(len == 20U);
    CONTRACT_STATUS(
        embrOsMessageReceive(&s_stream, data, 20U, &len, 0U), EMBR_OS_OK
    );
    CONTRACT_STATUS(
        embrOsMessageReceive(&s_stream, data, 20U, &len, 0U), EMBR_OS_EMPTY
    );
    CONTRACT_STATUS(s_start(s_sendMessages, EMBR_OS_PRIORITY_LOW), EMBR_OS_OK);
    for (uint32_t i = 0U; i < MESSAGES; ++i)
    {
        CONTRACT_STATUS(
            embrOsMessageReceive(&s_stream, data, sizeof data, &len, SOON_MS),
            EMBR_OS_OK
        );
        CONTRACT_REQUIRE(len == i % (sizeof data + 1U));
        for (uint32_t j = 0U; j < len; ++j)
        {
            CONTRACT_REQUIRE(data[j] == (uint8_t)i);
        }
    }
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
}

/* ==== Static Function Implementations: Pools ============================== */

static void
s_giveLater
(
    void *pArg
)
{
    (void)pArg;
    (void)embrOsSleepMs(10U);
    s_status =
        embrOsPoolGive(&s_pool, &s_blocks[EMBR_OS_POOL_BLOCK(BLOCK_BYTES)]);
}

static void
s_poolsFindMisuse
(
    void
)
{
    void    *pBlocks[BLOCKS];
    void    *pMore = NULL;
    uint32_t least = 0U;
    CONTRACT_STATUS(
        embrOsPoolInit(&s_pool, s_blocks + 1, BLOCK_BYTES, 1U), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(
        embrOsPoolInit(&s_pool, s_blocks, BLOCK_BYTES, BLOCKS), EMBR_OS_OK
    );
    for (uint32_t i = 0U; i < BLOCKS; ++i)
    {
        CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pBlocks[i], 0U), EMBR_OS_OK);
        CONTRACT_REQUIRE(((uintptr_t)pBlocks[i] % 16U) == 0U);
        (void)memset(pBlocks[i], (int)i, BLOCK_BYTES);
    }
    for (uint32_t i = 0U; i < BLOCKS; ++i)
    {
        CONTRACT_REQUIRE(((uint8_t *)pBlocks[i])[BLOCK_BYTES - 1U] == i);
    }
    CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pMore, 0U), EMBR_OS_EMPTY);
    CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pMore, 3U), EMBR_OS_TIMEOUT);
    CONTRACT_REQUIRE(pMore == NULL);
    // One that waits gets the next that comes back.
    CONTRACT_STATUS(s_start(s_giveLater, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pMore, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTaskJoin(&s_task, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(pMore == pBlocks[1] && s_status == EMBR_OS_OK);

    CONTRACT_STATUS(embrOsPoolGive(&s_pool, NULL), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        embrOsPoolGive(&s_pool, (uint8_t *)pBlocks[0] + 1), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(embrOsPoolGive(&s_pool, &least), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsPoolGive(&s_pool, pBlocks[0]), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsPoolGive(&s_pool, pBlocks[2]), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsPoolGive(&s_pool, pBlocks[0]), EMBR_OS_INVALID);
    CONTRACT_REQUIRE(embrOsPoolFree(&s_pool, &least) == 2U && least == 0U);
    // Written to after it was given back.
    (void)memset(pBlocks[2], 0xEE, BLOCK_BYTES);
    CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pMore, 0U), EMBR_OS_INVALID);
    CONTRACT_REQUIRE(pMore == NULL);
    // Also a single byte behind the link to the next one.
    CONTRACT_STATUS(
        embrOsPoolInit(&s_pool, s_blocks, BLOCK_BYTES, BLOCKS), EMBR_OS_OK
    );
    s_blocks[sizeof(void *)] ^= 1U;
    CONTRACT_STATUS(embrOsPoolTake(&s_pool, &pMore, 0U), EMBR_OS_INVALID);
}

/* ==== Static Function Implementations: Work =============================== */

static void
s_submitFromInterrupt
(
    void *pCtx
)
{
    for (uint32_t i = 0U; i < 3U; ++i)
    {
        (void)embrOsWorkSubmit((embrOsWork_t *)pCtx);
    }
}

static void
s_workRunsOnceForManySubmits
(
    void
)
{
    static embrOsWork_t sOne;
    static embrOsWork_t sOther;
    embrOsWork_t        never = {0};
    CONTRACT_STATUS(
        embrOsWorkInit(&sOne, &s_queue, s_countOne, NULL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsWorkSubmit(&sOne), EMBR_OS_INVALID);
    CONTRACT_STATUS(s_startQueue(), EMBR_OS_OK);
    CONTRACT_STATUS(s_startQueue(), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsWorkSubmit(&never), EMBR_OS_INVALID);
    for (uint32_t i = 1U; i <= 20U; ++i)
    {
        embrOsContractInterrupt(s_submitFromInterrupt, &sOne);
        CONTRACT_REQUIRE(s_awaitCount(i)); // A computer may run it in between
    }
    // A computer may have run it between two submits, and have one run left.
    CONTRACT_STATUS(embrOsWorkCancel(&sOne), EMBR_OS_OK);
    const uint32_t before = s_counted();
    CONTRACT_STATUS(
        embrOsWorkInit(&sOther, &s_queue, s_countOne, NULL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsWorkSubmitIn(&sOther, 60000U), EMBR_OS_OK);
    const embrOsDeadline_t due = embrOsDeadlineIn(20U);
    CONTRACT_STATUS(embrOsWorkSubmitIn(&sOne, 20U), EMBR_OS_OK);
    const uint32_t early = s_counted();
    CONTRACT_REQUIRE(early == before || embrOsDeadlineIsOver(due));
    CONTRACT_REQUIRE(s_awaitCount(before + 1U));
    CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == before + 1U);
    CONTRACT_STATUS(embrOsWorkSubmit(&sOther), EMBR_OS_OK); // Now, not then
    CONTRACT_REQUIRE(s_awaitCount(before + 2U));
    CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == before + 2U);
    const embrOsDeadline_t dueAgain = embrOsDeadlineIn(5U);
    CONTRACT_STATUS(embrOsWorkSubmitIn(&sOther, 5U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsWorkCancel(&sOther), EMBR_OS_OK);
    const bool bInTime = !embrOsDeadlineIsOver(dueAgain);
    CONTRACT_STATUS(embrOsWorkQueueStop(&s_queue, SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == before + 2U || !bInTime);
    CONTRACT_STATUS(embrOsWorkSubmit(&sOne), EMBR_OS_INVALID);
}

/** @brief Busy for a while, then submits itself again. */
static void
s_workAgain
(
    void *pCtx
)
{
    s_countOne(pCtx);
    (void)embrOsTaskSignal(s_caller, 1U);
    (void)embrOsSleepMs(2U);
    s_countOne(pCtx);
    (void)embrOsWorkSubmit(&s_again);
}

/** For the bug where a cancel returns while the work still runs, or it comes back. */
static void
s_cancelledMeansOver
(
    void
)
{
    CONTRACT_STATUS(s_startQueue(), EMBR_OS_OK);
    for (uint32_t i = 0U; i < 60U; ++i)
    {
        CONTRACT_STATUS(
            embrOsWorkInit(&s_again, &s_queue, s_workAgain, NULL), EMBR_OS_OK
        );
        CONTRACT_STATUS(embrOsWorkSubmit(&s_again), EMBR_OS_OK);
        CONTRACT_STATUS(embrOsTaskWaitSignal(1U, NULL, SOON_MS), EMBR_OS_OK);
        if ((i % 3U) != 0U)
        {
            CONTRACT_STATUS(embrOsSleepMs(i % 3U), EMBR_OS_OK);
        }
        CONTRACT_STATUS(embrOsWorkCancel(&s_again), EMBR_OS_OK);
        const uint32_t count = s_counted();
        CONTRACT_REQUIRE((count % 2U) == 0U); // Not in the middle of it
        // Whoever still uses it falls over this.
        (void)memset(&s_again, 0, sizeof s_again);
        CONTRACT_STATUS(embrOsSleepMs(4U), EMBR_OS_OK);
        CONTRACT_REQUIRE(s_counted() == count);
        const embrOsStatus_t left = embrOsTaskWaitSignal(1U, NULL, 0U);
        CONTRACT_REQUIRE(left == EMBR_OS_OK || left == EMBR_OS_TIMEOUT);
    }
    CONTRACT_STATUS(embrOsWorkQueueStop(&s_queue, SOON_MS), EMBR_OS_OK);
}

/* ==== Static Function Implementations: Timers ============================= */

static void
s_stopItself
(
    void *pCtx
)
{
    s_countOne(pCtx);
    if (s_counted() == 3U)
    {
        (void)embrOsTimerStop(&s_timer);
    }
}

static void
s_timersKeepTheirRate
(
    void
)
{
    CONTRACT_STATUS(s_startQueue(), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTimerInit(&s_timer, &s_queue, s_countOne, NULL), EMBR_OS_OK
    );
    const uint64_t startMs = embrOsNowMs64();
    CONTRACT_STATUS(embrOsTimerStart(&s_timer, 7U, 7U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsSleepMs(7U * 40U), EMBR_OS_OK);
    // A busy computer may be behind, and catches up. A period that drifts never does: it
    // loses one in ten.
    const embrOsDeadline_t end = embrOsDeadlineIn(SOON_MS);
    while (s_counted() + 3U < (uint32_t)(embrOsNowMs64() - startMs) / 7U &&
           !embrOsDeadlineIsOver(end))
    {
        CONTRACT_STATUS(embrOsSleepMs(1U), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(!embrOsDeadlineIsOver(end));
    CONTRACT_STATUS(embrOsTimerStop(&s_timer), EMBR_OS_OK);
    const uint32_t count   = s_counted();
    const uint32_t elapsed = (uint32_t)(embrOsNowMs64() - startMs);
    CONTRACT_REQUIRE(count <= elapsed / 7U);
    CONTRACT_STATUS(embrOsSleepMs(30U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == count);

    // Once; started over, it only counts from the last start.
    CONTRACT_STATUS(embrOsTimerStart(&s_timer, 1000U, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTimerStart(&s_timer, 10U, 0U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_awaitCount(count + 1U));
    CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == count + 1U);
    CONTRACT_STATUS(embrOsWorkQueueStop(&s_queue, SOON_MS), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTimerStop(&s_timer), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsTimerStart(&s_timer, 1U, 0U), EMBR_OS_INVALID);
}

static void
s_aTimerMayStopItself
(
    void
)
{
    CONTRACT_STATUS(s_startQueue(), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsTimerInit(&s_timer, &s_queue, s_stopItself, NULL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTimerStart(&s_timer, 0U, 2U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_awaitCount(3U));
    CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_counted() == 3U);
    CONTRACT_STATUS(embrOsWorkQueueStop(&s_queue, SOON_MS), EMBR_OS_OK);
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsContractLaterCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"StreamsKeepEachByte", s_streamsKeepEachByte, false},
        {"MessagesComeWhole", s_messagesComeWhole, false},
        {"PoolsFindMisuse", s_poolsFindMisuse, false},
        {"WorkRunsOnceForManySubmits", s_workRunsOnceForManySubmits, false},
        {"CancelledMeansOver", s_cancelledMeansOver, false},
        {"TimersKeepTheirRate", s_timersKeepTheirRate, false},
        {"ATimerMayStopItself", s_aTimerMayStopItself, false},
    };
    *pCount = sizeof kCases / sizeof kCases[0];
    return kCases;
}
