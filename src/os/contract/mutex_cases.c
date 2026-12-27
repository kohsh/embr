/**
 * @file mutex_cases.c
 * @brief What `mutex.h` promises.
 */

/* ==== Application Includes ================================================ */
#include "contract.h"

/* ==== Library Includes ==================================================== */
#include <embr/os/os.h>

/* ==== Constants =========================================================== */

#define TASKS       3U
#define STACK_BYTES 2048U
#define SOON_MS     5000U
#define ROUNDS      300U

/* ==== Static Variables ==================================================== */

static embrOsTaskObj_t  s_tasks[TASKS];
static embrOsMutexObj_t s_mutex;
static embrOsSpinLock_t s_spin;
static embrOsTaskRef_t  s_caller = NULL;
static uint32_t         s_shared =
    0U; /**< Guarded by whichever lock the case is about. */
static uint32_t                s_order[TASKS];
static uint32_t                s_ordered = 0U;
static embrOsStatus_t          s_status  = EMBR_OS_OK;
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
        .pName    = "locker",
        .entry    = entry,
        .pArg     = &s_order[index],
        .priority = priority,
    };
    return embrOsTaskStart(
        &s_tasks[index], &config, s_stacks[index], STACK_BYTES
    );
}

/** @brief Adds one so slowly that anybody who isn't kept out spoils it. */
static void
s_addSlowly
(
    void
)
{
    const volatile uint32_t before = s_shared;
    for (volatile uint32_t i = 0U; i < 20U; i = i + 1U)
    {
    }
    s_shared = before + 1U;
}

/* ==== Static Function Implementations: Mutex ============================== */

static void
s_addWithMutex
(
    void *pArg
)
{
    (void)pArg;
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        if (embrOsMutexLock(&s_mutex, SOON_MS) != EMBR_OS_OK)
        {
            return;
        }
        s_addSlowly();
        if ((i % 8U) == 0U)
        {
            (void)embrOsSleepMs(1U); // Let the others run into it
        }
        (void)embrOsMutexUnlock(&s_mutex);
    }
}

static void
s_oneAtATime
(
    void
)
{
    CONTRACT_STATUS(embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN), EMBR_OS_OK);
    s_shared = 0U;
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_start(i, s_addWithMutex, (uint8_t)(EMBR_OS_PRIORITY_LOW + i)),
            EMBR_OS_OK
        );
    }
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], 60000U), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(s_shared == TASKS * ROUNDS);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
}

static void
s_tryWhatIsntAllowed
(
    void *pArg
)
{
    (void)pArg;
    const uint64_t startUs = embrOsContractNowUs();
    s_status               = embrOsMutexLock(&s_mutex, 10U);
    if (s_status == EMBR_OS_TIMEOUT &&
        embrOsContractNowUs() - startUs >= 10000U &&
        embrOsMutexLock(&s_mutex, EMBR_OS_NO_WAIT) == EMBR_OS_TIMEOUT)
    {
        s_status = embrOsMutexUnlock(&s_mutex); // Somebody else's
    }
}

static void
s_misuseIsReported
(
    void
)
{
    embrOsMutexObj_t never = {{0}};
    CONTRACT_STATUS(embrOsMutexLock(&never, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsMutexLock(NULL, 0U), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsMutexUnlock(&never), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsMutexDeinit(&never), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        embrOsMutexInit(NULL, EMBR_OS_MUTEX_PLAIN), EMBR_OS_INVALID
    );

    CONTRACT_STATUS(embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(
        embrOsMutexLock(&s_mutex, EMBR_OS_WAIT_FOREVER), EMBR_OS_INVALID
    );
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        s_start(0U, s_tryWhatIsntAllowed, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_status == EMBR_OS_INVALID);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_INVALID);
}

static void
s_tryOnce
(
    void *pArg
)
{
    (void)pArg;
    s_status = embrOsMutexLock(&s_mutex, EMBR_OS_NO_WAIT);
    if (s_status == EMBR_OS_OK)
    {
        (void)embrOsMutexUnlock(&s_mutex);
    }
}

static void
s_aRecursiveOneCounts
(
    void
)
{
    CONTRACT_STATUS(
        embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_RECURSIVE), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(
        s_start(0U, s_tryOnce, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_status == EMBR_OS_TIMEOUT);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_INVALID);
    CONTRACT_STATUS(
        s_start(0U, s_tryOnce, EMBR_OS_PRIORITY_NORMAL), EMBR_OS_OK
    );
    CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[0], SOON_MS), EMBR_OS_OK);
    CONTRACT_REQUIRE(s_status == EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
}

static void
s_lockAndSayWhen
(
    void *pArg
)
{
    uint32_t *pWhen = (uint32_t *)pArg;
    (void)embrOsTaskSignal(s_caller, 1U);
    if (embrOsMutexLock(&s_mutex, SOON_MS) == EMBR_OS_OK)
    {
        *pWhen = ++s_ordered;
        (void)embrOsMutexUnlock(&s_mutex);
    }
}

static void
s_theHighestPriorityGetsItFirst
(
    void
)
{
    static const uint8_t kPriorities[TASKS] = {
        EMBR_OS_PRIORITY_LOW,
        EMBR_OS_PRIORITY_REALTIME,
        EMBR_OS_PRIORITY_HIGH,
    };
    embrOsTaskRef_t self = embrOsTaskSelf();
    const uint8_t   mine = embrOsTaskPriority(self);
    CONTRACT_STATUS(embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    s_ordered = 0U;
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_start(i, s_lockAndSayWhen, kPriorities[i]), EMBR_OS_OK
        );
        CONTRACT_STATUS(embrOsTaskWaitSignal(1U, NULL, SOON_MS), EMBR_OS_OK);
        CONTRACT_STATUS(embrOsSleepMs(20U), EMBR_OS_OK); // Until it waits
    }
    // They lend it theirs, so that nothing between can keep it from finishing.
    CONTRACT_REQUIRE(embrOsTaskPriority(self) == EMBR_OS_PRIORITY_REALTIME);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_REQUIRE(embrOsTaskPriority(self) == mine);
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], SOON_MS), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(s_order[1] == 1U && s_order[2] == 2U && s_order[0] == 3U);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
}

static void
s_lockFromInterrupt
(
    void *pCtx
)
{
    bool *pOk = (bool *)pCtx;
    *pOk      = embrOsMutexLock(&s_mutex, 0U) == EMBR_OS_CONTEXT &&
                embrOsMutexUnlock(&s_mutex) == EMBR_OS_CONTEXT;
}

static void
s_anInterruptCantLock
(
    void
)
{
    bool bOk = false;
    CONTRACT_STATUS(embrOsMutexInit(&s_mutex, EMBR_OS_MUTEX_PLAIN), EMBR_OS_OK);
    embrOsContractInterrupt(s_lockFromInterrupt, &bOk);
    CONTRACT_REQUIRE(bOk);
    CONTRACT_STATUS(embrOsMutexLock(&s_mutex, 0U), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexUnlock(&s_mutex), EMBR_OS_OK);
    CONTRACT_STATUS(embrOsMutexDeinit(&s_mutex), EMBR_OS_OK);
}

/* ==== Static Function Implementations: Spin Lock ========================== */

static void
s_addWithSpinLock
(
    void *pArg
)
{
    (void)pArg;
    const embrOsSpinState_t state = embrOsSpinLockTake(&s_spin);
    s_addSlowly();
    embrOsSpinLockGive(&s_spin, state);
}

static void
s_addManyWithSpinLock
(
    void *pArg
)
{
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        s_addWithSpinLock(pArg);
        if ((i % 64U) == 0U)
        {
            (void)embrOsSleepMs(1U);
        }
    }
}

static void
s_aSpinLockKeepsInterruptsOut
(
    void
)
{
    embrOsSpinLockInit(&s_spin);
    s_shared = 0U;
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(
            s_start(i, s_addManyWithSpinLock, EMBR_OS_PRIORITY_NORMAL),
            EMBR_OS_OK
        );
    }
    for (uint32_t i = 0U; i < ROUNDS; ++i)
    {
        embrOsContractInterrupt(s_addWithSpinLock, NULL);
    }
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        CONTRACT_STATUS(embrOsTaskJoin(&s_tasks[i], 60000U), EMBR_OS_OK);
    }
    CONTRACT_REQUIRE(s_shared == (TASKS + 1U) * ROUNDS);
    // Two at once, given back in the opposite order, leave the kernel as it was.
    embrOsSpinLock_t other;
    embrOsSpinLockInit(&other);
    const embrOsSpinState_t outer = embrOsSpinLockTake(&s_spin);
    const embrOsSpinState_t inner = embrOsSpinLockTake(&other);
    embrOsSpinLockGive(&other, inner);
    embrOsSpinLockGive(&s_spin, outer);
    CONTRACT_STATUS(embrOsSleepMs(1U), EMBR_OS_OK);
}

/* ==== Function Implementations ============================================ */

const embrOsContractCase_t *
embrOsContractMutexCases
(
    size_t *pCount
)
{
    static const embrOsContractCase_t kCases[] = {
        {"OneAtATime", s_oneAtATime, false},
        {"MisuseIsReported", s_misuseIsReported, false},
        {"ARecursiveOneCounts", s_aRecursiveOneCounts, false},
        {
            "TheHighestPriorityGetsItFirst",
            s_theHighestPriorityGetsItFirst,
            false,
        },
        {"AnInterruptCantLock", s_anInterruptCantLock, false},
        {"ASpinLockKeepsInterruptsOut", s_aSpinLockKeepsInterruptsOut, false},
    };
    *pCount = sizeof kCases / sizeof kCases[0];
    return kCases;
}
