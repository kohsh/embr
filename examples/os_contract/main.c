/**
 * @file main.c
 * @brief What `embr/os/legacy.h` promises, checked on the real kernel: waits that are never too
 *        short, periods that don't drift, locks that lock, and tasks that end.
 */

/* ==== Library Includes ==================================================== */
#include <embr/example/example.h>
#include <embr/hal/atomic.h>
#include <embr/hal/system.h>
#include <embr/hal/timer.h>
#include <embr/os/legacy.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Constants =========================================================== */

#define STACK_WORDS   1024U
#define TEST_PRIORITY 5U
#define SLACK_US      400U /**< What the calls themselves take. */
#define SPIN_MS 400U    /**< How long the task in the middle keeps the core. */
#define WORK    400000U /**< Some 30 ms, while the lock is held. */

/* ==== Static Variables ==================================================== */

static embrOs_t          s_os;
static uint32_t          s_tickUs = 0U;
static embrOsSem_t      *s_pSem   = NULL;
static embrOsMutex_t    *s_pMutex = NULL;
static embrHalTimer_t    s_timer;
static volatile uint32_t s_lowHolds = 0U;
static volatile uint32_t s_ended    = 0U;
static volatile uint32_t s_work     = 0U;
static volatile bool     s_bDigging = false;

/* ==== Forward Declarations ================================================ */

static void     s_testTask(void *pArg);
static void     s_measureTick(void);
static void     s_waits(void);
static void     s_checkWait(uint32_t kind, uint32_t ms);
static void     s_periods(void);
static void     s_clock(void);
static void     s_semaphore(void);
static void     s_queue(void);
static void     s_mutex(void);
static void     s_endings(void);
static void     s_stack(void);
static void     s_lowTask(void *pArg);
static void     s_middleTask(void *pArg);
static void     s_shortTask(void *pArg);
static void     s_overflow(void);
static void     s_deepTask(void *pArg);
static uint32_t s_dig(uint32_t depth);
static void     s_onFatal(void *pCtx, const char *pReason);
static void     s_onTimer(void *pCtx);
static uint32_t s_nowUs(void);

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
        .onFatal         = s_onFatal,
    };
    embrExampleInit("os_contract");
    static const embrHalClockSource_t kSource = {.unit = 5U, .irqPrio = 6U};
    embrExampleRequire(embrHalClockStart(&kSource), "no clock");
    s_os     = embrOsCreate(&kOs);
    s_pSem   = embrOsSemCreateBinary(&s_os);
    s_pMutex = embrOsMutexCreate(&s_os);
    embrExampleRequire(
        s_pSem != NULL && s_pMutex != NULL &&
            embrOsTaskCreate(
                &s_os, s_testTask, "test", STACK_WORDS, NULL, TEST_PRIORITY
            ) != NULL,
        "no memory"
    );
    (void)embrOsSemTake(&s_os, s_pSem, 0U);
    embrOsStartScheduler(&s_os);
    for (;;)
    {
        embrOsDelayMs(&s_os, 1000U);
    }
}

/* ==== Static Function Implementations ===================================== */

static void
s_testTask
(
    void *pArg
)
{
    (void)pArg;
    s_measureTick();
    s_waits();
    s_periods();
    s_clock();
    s_semaphore();
    s_queue();
    s_mutex();
    s_endings();
    s_stack();
    s_overflow();
}

/** @brief The time between two changes of the clock that the kernel counts. */
static void
s_measureTick
(
    void
)
{
    uint32_t atUs = 0U;
    for (uint32_t i = 0U; i < 2U; ++i)
    {
        const uint32_t before = embrOsNowMs(&s_os);
        while (embrOsNowMs(&s_os) == before)
        {
        }
        s_tickUs = s_nowUs() - atUs;
        atUs     = s_nowUs();
    }
    embrExamplePrintValue("a tick, us", s_tickUs);
#ifdef EMBR_OS_TICK_HZ
    embrExampleRequire(
        s_tickUs + 100U > 1000000U / EMBR_OS_TICK_HZ &&
            s_tickUs < (1000000U / EMBR_OS_TICK_HZ) + 100U,
        "the kernel runs at another tick rate"
    );
#endif
}

/** @brief At least as long as asked, wherever in a tick it starts, and not much longer. */
static void
s_waits
(
    void
)
{
    for (uint32_t kind = 0U; kind < 4U; ++kind)
    {
        for (uint32_t ms = 1U; ms <= 25U; ms += 3U)
        {
            for (uint32_t part = 0U; part < 4U; ++part)
            {
                const uint32_t start = embrOsNowMs(&s_os);
                while (embrOsNowMs(&s_os) == start)
                {
                }
                embrHalClockDelayUs((s_tickUs * part) / 4U);
                s_checkWait(kind, ms);
            }
        }
    }
    embrExamplePrint("waits");
}

static void
s_checkWait
(
    uint32_t kind,
    uint32_t ms
)
{
    static embrOsQueue_t *s_pEmpty = NULL;
    if (s_pEmpty == NULL)
    {
        s_pEmpty = embrOsQueueCreate(&s_os, 1U, 1U);
    }
    uint8_t        item  = 0U;
    bool           bCame = false;
    const uint32_t start = s_nowUs();
    switch (kind)
    {
        case 0U: embrOsDelayMs(&s_os, ms); break;
        case 1U: bCame = embrOsSemTake(&s_os, s_pSem, ms); break;
        case 2U: bCame = embrOsQueueReceive(&s_os, s_pEmpty, &item, ms); break;
        default: bCame = embrOsTaskNotifyTake(&s_os, ms) != 0U; break;
    }
    const uint32_t tookUs = s_nowUs() - start;
    if (bCame || tookUs < ms * 1000U ||
        tookUs > (ms * 1000U) + (2U * s_tickUs) + SLACK_US)
    {
        embrExamplePrintValue("kind", kind);
        embrExamplePrintValue("asked, ms", ms);
        embrExamplePrintValue("took, us", tookUs);
        embrExampleRequire(false, "a wait of the wrong length");
    }
}

static void
s_periods
(
    void
)
{
    enum
    {
        PERIODS   = 60,
        PERIOD_MS = 7
    };
    uint32_t       last  = embrOsNowMs(&s_os);
    const uint32_t start = last;
    embrOsDelayUntilMs(&s_os, &last, PERIOD_MS);
    const uint32_t startUs = s_nowUs();
    for (uint32_t i = 1U; i < PERIODS; ++i)
    {
        embrHalClockDelayUs(2000U); // Its work must not lengthen the period
        embrOsDelayUntilMs(&s_os, &last, PERIOD_MS);
    }
    const uint32_t tookUs = s_nowUs() - startUs;
    const uint32_t wantUs = (PERIODS - 1U) * PERIOD_MS * 1000U;
    embrExamplePrintValue("59 periods of 7 ms, us", tookUs);
    embrExampleRequire(last - start == PERIODS * PERIOD_MS, "it lost a period");
    embrExampleRequire(
        tookUs + s_tickUs + SLACK_US >= wantUs &&
            tookUs <= wantUs + s_tickUs + SLACK_US,
        "the periods drift"
    );
}

/** @brief The kernel's clock against the microsecond clock. */
static void
s_clock
(
    void
)
{
    const uint32_t startMs = embrOsNowMs(&s_os);
    const uint32_t startUs = s_nowUs();
    embrOsDelayMs(&s_os, 500U);
    const uint32_t ms = embrOsNowMs(&s_os) - startMs;
    const uint32_t us = s_nowUs() - startUs;
    embrExampleRequire(
        (ms * 1000U) + s_tickUs + 1000U >= us &&
            ms * 1000U <= us + s_tickUs + 1000U,
        "the clock is wrong"
    );
    embrExamplePrint("periods and the clock");
}

static void
s_semaphore
(
    void
)
{
    embrOsSemGive(&s_os, s_pSem);
    embrOsSemGive(&s_os, s_pSem);
    embrExampleRequire(embrOsSemTake(&s_os, s_pSem, 0U), "a give was lost");
    embrExampleRequire(!embrOsSemTake(&s_os, s_pSem, 0U), "it isn't binary");

    // An interrupt wakes the waiting task at once, not with the next tick.
    embrHalTimerInit(&s_timer, s_onTimer, NULL);
    for (uint32_t i = 0U; i < 50U; ++i)
    {
        const uint32_t start = s_nowUs();
        embrExampleRequire(
            embrHalTimerStartOnce(&s_timer, 300U) == EMBR_HAL_OK, "no timer"
        );
        embrExampleRequire(
            embrOsSemTake(&s_os, s_pSem, 1000U), "the interrupt's give was lost"
        );
        embrExampleRequire(
            s_nowUs() - start < 300U + SLACK_US, "it woke too late"
        );
    }
    embrExamplePrint("semaphore");
}

static void
s_queue
(
    void
)
{
    embrOsQueue_t *pQueue = embrOsQueueCreate(&s_os, 3U, sizeof(uint32_t));
    embrExampleRequire(pQueue != NULL, "no queue");
    for (uint32_t i = 1U; i <= 3U; ++i)
    {
        embrExampleRequire(embrOsQueueSend(&s_os, pQueue, &i, 0U), "no room");
    }
    const uint32_t extra = 4U;
    embrExampleRequire(
        !embrOsQueueSend(&s_os, pQueue, &extra, 5U), "more than it holds"
    );
    for (uint32_t i = 1U; i <= 3U; ++i)
    {
        uint32_t item = 0U;
        embrExampleRequire(
            embrOsQueueReceive(&s_os, pQueue, &item, 0U) && item == i,
            "the order is wrong"
        );
    }
    embrExamplePrint("queue");
}

/**
 * @brief While a low task holds the lock that this one waits for, it runs before a middle
 *        one that wants the core for itself.
 */
static void
s_mutex
(
    void
)
{
    embrExampleRequire(
        !embrOsMutexLock(&s_os, NULL, 0U), "a missing mutex locks"
    );
    embrExampleRequire(
        embrOsTaskCreate(&s_os, s_lowTask, "low", STACK_WORDS, NULL, 1U) !=
            NULL,
        "no task"
    );
    while (embrHalAtomicLoadU32Acq(&s_lowHolds) == 0U)
    {
        embrOsDelayMs(&s_os, 1U);
    }
    embrExampleRequire(
        embrOsTaskCreate(
            &s_os, s_middleTask, "middle", STACK_WORDS, NULL, 2U
        ) != NULL,
        "no task"
    );
    const uint32_t start = s_nowUs();
    embrExampleRequire(
        !embrOsMutexLock(&s_os, s_pMutex, 0U), "two hold the mutex"
    );
    embrExampleRequire(
        embrOsMutexLock(&s_os, s_pMutex, 2000U), "the lock never came"
    );
    const uint32_t tookUs = s_nowUs() - start;
    embrOsMutexUnlock(&s_os, s_pMutex);
    embrExamplePrintValue("waited for the lock, us", tookUs);
    embrExampleRequire(
        tookUs < (SPIN_MS * 1000U) / 2U, "a middle task held it up"
    );
    embrOsDelayMs(&s_os, SPIN_MS + 50U);
}

/** @brief A task whose function returns is gone, with its memory. */
static void
s_endings
(
    void
)
{
    enum
    {
        TASKS = 30
    };
    embrOsHeapStats_t before = {0};
    embrOsHeapStats_t after  = {0};
    embrOsGetHeapStats(&s_os, &before);
    for (uint32_t i = 0U; i < TASKS; ++i)
    {
        embrExampleRequire(
            embrOsTaskCreate(
                &s_os, s_shortTask, "short", STACK_WORDS, (void *)&s_ended, 1U
            ) != NULL,
            "memory ran out"
        );
        // The idle task takes the memory back.
        embrOsDelayMs(&s_os, 2U + ((3U * s_tickUs) / 1000U));
    }
    embrOsGetHeapStats(&s_os, &after);
    embrExampleRequire(
        embrHalAtomicLoadU32Acq(&s_ended) == TASKS, "a task didn't run"
    );
    embrExamplePrintValue("heap before", before.freeBytes);
    embrExamplePrintValue("heap after", after.freeBytes);
    embrExampleRequire(
        after.freeBytes + 256U >= before.freeBytes, "tasks leave memory behind"
    );
}

static void
s_stack
(
    void
)
{
    const uint16_t left =
        embrOsGetTaskStackHwm(&s_os, embrOsTaskCurrent(&s_os));
    embrExamplePrintValue("stack left, words", left);
    embrExampleRequire(left > 0U && left < STACK_WORDS, "impossible");
}

static void
s_lowTask
(
    void *pArg
)
{
    (void)pArg;
    embrExampleRequire(
        embrOsMutexLock(&s_os, s_pMutex, 1000U), "it can't be locked"
    );
    embrHalAtomicStoreU32Rel(&s_lowHolds, 1U);
    // Work, not time: it only gets done while this task has the core.
    while (s_work < WORK)
    {
        s_work = s_work + 1U;
    }
    embrOsMutexUnlock(&s_os, s_pMutex);
}

static void
s_middleTask
(
    void *pArg
)
{
    (void)pArg;
    const uint32_t start = s_nowUs();
    while (s_nowUs() - start < SPIN_MS * 1000U)
    {
    }
}

static void
s_shortTask
(
    void *pArg
)
{
    // One of them runs at a time.
    volatile uint32_t *pCount = (volatile uint32_t *)pArg;
    embrHalAtomicStoreU32Rel(pCount, embrHalAtomicLoadU32Acq(pCount) + 1U);
}

/** @brief The last test: a stack that is used up. The program hears of it, and ends there. */
static void
s_overflow
(
    void
)
{
    s_bDigging = true;
    embrExampleRequire(
        embrOsTaskCreate(&s_os, s_deepTask, "deep", STACK_WORDS, NULL, 1U) !=
            NULL,
        "no task"
    );
    embrOsDelayMs(&s_os, 500U);
    embrExampleRequire(false, "nobody noticed the overflow");
}

static void
s_deepTask
(
    void *pArg
)
{
    (void)pArg;
    s_work = s_dig(0U);
    embrOsDelayMs(&s_os, 1U); // The kernel looks when it changes tasks
}

/** @brief Down to the last word of the stack, and not beyond it. */
static uint32_t
s_dig
(
    uint32_t depth
)
{
    volatile uint32_t here[4] = {depth, depth, depth, depth};
    if (embrOsGetTaskStackHwm(&s_os, embrOsTaskCurrent(&s_os)) > 0U)
    {
        here[0] = s_dig(depth + 1U);
    }
    return here[0] + here[3];
}

static void
s_onFatal
(
    void       *pCtx,
    const char *pReason
)
{
    (void)pCtx;
    embrExampleFatal();
    if (s_bDigging)
    {
        embrExamplePass();
    }
    embrExampleRequire(false, pReason);
}

static void
s_onTimer
(
    void *pCtx
)
{
    (void)pCtx;
    embrOsSemGiveFromIsr(&s_os, s_pSem);
}

static uint32_t
s_nowUs
(
    void
)
{
    return (uint32_t)embrHalClockUs();
}
