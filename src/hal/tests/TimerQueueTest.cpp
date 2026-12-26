/**
 * @file TimerQueueTest.cpp
 * @brief The timer list and the callback slot that tasks and interrupts share, with
 *        the interrupt at every place it can come, and on another core.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "../irq/irq_slot.h"
#include "../irq/timer_queue.h"
}

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{

/* ==== A Chip With One Core ================================================ */

/**
 * @brief The chip as the shared code sees it. Whatever both sides touch is behind the
 *        lock, so an interrupt can only come just before a lock is taken or just after
 *        it is given back: `injectAt` picks one of those places.
 */
struct Chip
{
    uint64_t              now      = 1000U;
    uint64_t              alarm    = UINT64_MAX;
    int                   depth    = 0;
    int                   places   = 0;
    int                   injectAt = -1;
    bool                  bInIrq   = false;
    std::function<void()> interrupt;
} g_chip; // NOLINT(readability-identifier-naming)

void
place()
{
    if (g_chip.depth == 0 && !g_chip.bInIrq &&
        g_chip.places++ == g_chip.injectAt)
    {
        g_chip.bInIrq = true;
        g_chip.interrupt();
        g_chip.bInIrq = false;
    }
}

constexpr embrHalTimerPort_t kPort = {
    .irq =
        {
            .lock =
                []
            {
                place();
                g_chip.depth++;
                return uint32_t{0U};
            },
            .unlock =
                [](uint32_t)
            {
                g_chip.depth--;
                place();
            },
            .core = [] { return uint32_t{0U}; },
        },
    .nowUs    = [] { return g_chip.now; },
    .setAlarm = [](uint64_t dueUs) { g_chip.alarm = dueUs; },
};

/** @brief A queue on a fresh chip, and what its timers did. */
class HalTimerQueueTest : public ::testing::Test
{
  protected:
    HalTimerQueueTest()
    {
        g_chip = Chip{};
    }

    /** @brief A timer that writes @p name to the m_log. */
    struct Named
    {
        embrHalTimer_t        timer{};
        std::string           name;
        HalTimerQueueTest    *pTest = nullptr;
        std::function<void()> then;
    };

    void ready(
        Named      &timer,
        const char *pName
    )
    {
        timer.name           = pName;
        timer.pTest          = this;
        timer.timer.pCtx     = &timer;
        timer.timer.callback = [](void *pCtx)
        {
            const auto *pTimer    = static_cast<const Named *>(pCtx);
            pTimer->pTest->m_log += pTimer->name;
            if (pTimer->then)
            {
                pTimer->then();
            }
        };
    }

    /** @brief Lets time pass, with an interrupt whenever the alarm is due. */
    void runUntil(
        uint64_t end
    )
    {
        while (g_chip.alarm <= end)
        {
            g_chip.now   = std::max(g_chip.now, g_chip.alarm) + m_lateUs;
            g_chip.alarm = UINT64_MAX;
            embrHalTimerQueueRun(&m_queue);
        }
        g_chip.now = std::max(g_chip.now, end);
    }

    /** @brief The list is in order, and every timer in it knows. */
    void expectSound() const
    {
        uint64_t last = 0U;
        for (const embrHalTimer_t *pAt = m_queue.pFirst; pAt != nullptr;
             pAt                       = pAt->pNext)
        {
            EXPECT_TRUE(pAt->bQueued);
            EXPECT_GE(pAt->dueUs, last);
            last = pAt->dueUs;
        }
        if (m_queue.pFirst != nullptr)
        {
            EXPECT_LE(g_chip.alarm, m_queue.pFirst->dueUs)
                << "nobody would wake for the first one";
        }
    }

    embrHalTimerQueue_t m_queue{
        .pPort    = &kPort,
        .pFirst   = nullptr,
        .pCurrent = nullptr,
        .running  = 0U,
    };
    std::string m_log;
    uint64_t    m_lateUs = 0U; /**< How long the interrupt takes to come. */
};

} // namespace

/* ==== Tests: One After the Other ========================================== */

TEST_F(
    HalTimerQueueTest,
    CallsInTheOrderTheyAreDue
)
{
    Named a;
    Named b;
    Named c;
    ready(a, "a");
    ready(b, "b");
    ready(c, "c");
    embrHalTimerQueueStart(&m_queue, &a.timer, 300U, 0U);
    embrHalTimerQueueStart(&m_queue, &b.timer, 100U, 0U);
    embrHalTimerQueueStart(&m_queue, &c.timer, 100U, 0U);
    expectSound();
    runUntil(1050U);
    EXPECT_EQ(m_log, "");
    runUntil(1100U);
    EXPECT_EQ(m_log, "bc") << "together, in the order they were started";
    runUntil(2000U);
    EXPECT_EQ(m_log, "bca");
    EXPECT_FALSE(a.timer.bQueued);
}

TEST_F(
    HalTimerQueueTest,
    APeriodDoesntDrift
)
{
    std::vector<uint64_t> times;
    Named                 a;
    ready(a, "a");
    a.then = [&]
    {
        times.push_back(g_chip.now);
        g_chip.now +=
            7U; // The callback, and the interrupt before it, take time
    };
    m_lateUs = 3U;
    embrHalTimerQueueStart(&m_queue, &a.timer, 100U, 100U);
    runUntil(1500U);
    EXPECT_EQ(
        times, (std::vector<uint64_t>{1103U, 1203U, 1303U, 1403U, 1503U})
    );
}

TEST_F(
    HalTimerQueueTest,
    MissedPeriodsAreLeftOutInStep
)
{
    std::vector<uint64_t> times;
    Named                 a;
    ready(a, "a");
    a.then = [&]
    {
        times.push_back(g_chip.now);
        if (times.size() == 1U)
        {
            g_chip.now += 250U; // Interrupts were off for two and a half
        }
    };
    embrHalTimerQueueStart(&m_queue, &a.timer, 100U, 100U);
    runUntil(1700U);
    EXPECT_EQ(
        times, (std::vector<uint64_t>{1100U, 1350U, 1400U, 1500U, 1600U, 1700U})
    );
}

TEST_F(
    HalTimerQueueTest,
    ACallbackMayStopAndStartItself
)
{
    Named a;
    Named b;
    ready(a, "a");
    ready(b, "b");
    int times = 0;
    a.then    = [&]
    {
        if (++times == 3)
        {
            embrHalTimerQueueStop(&m_queue, &a.timer);
            embrHalTimerQueueStart(&m_queue, &b.timer, 10U, 0U);
        }
    };
    b.then = [&]
    {
        if (++times < 6)
        {
            embrHalTimerQueueStart(&m_queue, &b.timer, 10U, 0U);
        }
    };
    embrHalTimerQueueStart(&m_queue, &a.timer, 100U, 100U);
    runUntil(5000U);
    EXPECT_EQ(m_log, "aaabbb");
    EXPECT_EQ(m_queue.pFirst, nullptr);
}

TEST_F(
    HalTimerQueueTest,
    StartingOverMovesTheTime
)
{
    Named a;
    ready(a, "a");
    embrHalTimerQueueStart(&m_queue, &a.timer, 100U, 0U);
    g_chip.now = 1090U;
    embrHalTimerQueueStart(&m_queue, &a.timer, 100U, 0U);
    runUntil(1189U);
    EXPECT_EQ(m_log, "");
    runUntil(1190U);
    EXPECT_EQ(m_log, "a");
}

/* ==== Tests: The Interrupt Everywhere ===================================== */

/**
 * For the bug where the list is changed, or the alarm set, outside the lock: the
 * interrupt then finds half a list, or a timer that nobody wakes for.
 */
TEST_F(
    HalTimerQueueTest,
    AnInterruptAtEveryPlaceKeepsTheListSound
)
{
    int last = 0;
    for (int at = 0; at <= last; ++at)
    {
        SCOPED_TRACE(at);
        g_chip  = Chip{};
        m_queue = {
            .pPort    = &kPort,
            .pFirst   = nullptr,
            .pCurrent = nullptr,
            .running  = 0U,
        };
        m_log.clear();
        Named a;
        Named b;
        Named c;
        ready(a, "a");
        ready(b, "b");
        ready(c, "c");
        g_chip.injectAt  = at;
        g_chip.interrupt = [&]
        {
            g_chip.now += 60U; // Late enough that a and b may be due
            embrHalTimerQueueRun(&m_queue);
        };
        embrHalTimerQueueStart(&m_queue, &a.timer, 50U, 0U);
        embrHalTimerQueueStart(&m_queue, &b.timer, 40U, 70U);
        embrHalTimerQueueStart(&m_queue, &c.timer, 200U, 0U);
        embrHalTimerQueueStop(&m_queue, &b.timer);
        const std::string before = m_log;
        expectSound();
        last            = std::max(last, g_chip.places);
        g_chip.injectAt = -1;

        runUntil(3000U);
        EXPECT_EQ(std::count(m_log.begin(), m_log.end(), 'a'), 1);
        EXPECT_EQ(std::count(m_log.begin(), m_log.end(), 'c'), 1);
        EXPECT_EQ(
            std::count(m_log.begin(), m_log.end(), 'b'),
            std::count(before.begin(), before.end(), 'b')
        ) << "called after it was stopped";
    }
    EXPECT_GE(last, 8) << "the interrupt had somewhere to come";
}

/** For the bug where a slot is read, then cleared by an interrupt, then called. */
TEST_F(
    HalTimerQueueTest,
    ASlotIsNeverCalledAfterItWasCleared
)
{
    int last = 0;
    for (int at = 0; at <= last; ++at)
    {
        SCOPED_TRACE(at);
        g_chip = Chip{};
        embrHalIrqSlot_t slot{};
        int              calls = 0;
        const auto       count = [](void *pCtx)
        {
            ++*static_cast<int *>(pCtx);
        };
        g_chip.injectAt  = at;
        g_chip.interrupt = [&]
        {
            embrHalIrqSlotRun(&slot, &kPort.irq);
        };
        EXPECT_TRUE(embrHalIrqSlotSet(&slot, &kPort.irq, count, &calls));
        EXPECT_FALSE(embrHalIrqSlotSet(&slot, &kPort.irq, count, &calls))
            << "taken";
        embrHalIrqSlotClear(&slot, &kPort.irq);
        const int before = calls;
        last             = std::max(last, g_chip.places);
        g_chip.injectAt  = -1;
        embrHalIrqSlotRun(&slot, &kPort.irq);
        EXPECT_EQ(calls, before);
        EXPECT_EQ(slot.running, 0U);
        EXPECT_TRUE(embrHalIrqSlotSet(&slot, &kPort.irq, count, &calls));
    }
    EXPECT_GE(last, 6);
}

/* ==== Tests: The Interrupt on the Other Core ============================== */

namespace
{

/** @brief A chip with two cores, each a thread; interrupts run on core 1. */
std::mutex            g_twoCores;  // NOLINT(readability-identifier-naming)
std::atomic<uint64_t> g_time{0U};  // NOLINT(readability-identifier-naming)
thread_local uint32_t t_core = 0U; // NOLINT(readability-identifier-naming)

constexpr embrHalTimerPort_t kTwoCores = {
    .irq =
        {
            .lock =
                []
            {
                g_twoCores.lock();
                return uint32_t{0U};
            },
            .unlock = [](uint32_t) { g_twoCores.unlock(); },
            .core   = [] { return t_core; },
        },
    .nowUs    = [] { return g_time.fetch_add(1U); },
    .setAlarm = [](uint64_t) {},
};

/** @brief What a callback uses, and its owner takes away once it has stopped. */
struct Resource
{
    int  value  = 0; // Plain: ThreadSanitizer sees any use that isn't ordered
    bool bAlive = false;
};

} // namespace

/**
 * For the bug where stop returns while the callback still runs on the other core:
 * the callback then uses what its owner has already torn down.
 */
TEST(
    HalTwoCoresTest,
    AStoppedTimersCallbackIsOver
)
{
    embrHalTimerQueue_t queue{
        .pPort    = &kTwoCores,
        .pFirst   = nullptr,
        .pCurrent = nullptr,
        .running  = 0U,
    };
    std::atomic<bool> bStop{false};
    std::atomic<int>  bad{0};
    std::atomic<int>  calls{0};
    struct Shared
    {
        Resource          resource;
        std::atomic<int> *pBad;
        std::atomic<int> *pCalls;
    } shared{.resource = {}, .pBad = &bad, .pCalls = &calls};

    std::thread other(
        [&]
        {
            t_core = 1U;
            while (!bStop.load())
            {
                embrHalTimerQueueRun(&queue);
            }
        }
    );
    embrHalTimer_t timer{};
    timer.pCtx     = &shared;
    timer.callback = [](void *pCtx)
    {
        auto *pShared = static_cast<Shared *>(pCtx);
        if (!pShared->resource.bAlive)
        {
            pShared->pBad->fetch_add(1);
        }
        pShared->resource.value++;
        pShared->pCalls->fetch_add(1);
    };
    for (int round = 0; round < 3000; ++round)
    {
        shared.resource.bAlive = true;
        embrHalTimerQueueStart(&queue, &timer, 1U, 1U);
        for (int i = 0; i < (round % 7) * 20; ++i)
        {
            std::this_thread::yield();
        }
        embrHalTimerQueueStop(&queue, &timer);
        shared.resource.bAlive = false;
        shared.resource.value  = 0;
    }
    bStop = true;
    other.join();
    EXPECT_EQ(bad.load(), 0);
    EXPECT_GT(calls.load(), 100)
        << "the callback hardly ran: this proves nothing";
}

/** The same for a slot, which GPIO interrupts use. */
TEST(
    HalTwoCoresTest,
    AClearedSlotsCallbackIsOver
)
{
    embrHalIrqSlot_t  slot{};
    std::atomic<bool> bStop{false};
    std::atomic<int>  calls{0};
    struct Shared
    {
        Resource          resource;
        std::atomic<int> *pCalls;
        int               bad = 0;
    } shared{.resource = {}, .pCalls = &calls};

    std::thread other(
        [&]
        {
            t_core = 1U;
            while (!bStop.load())
            {
                embrHalIrqSlotRun(&slot, &kTwoCores.irq);
            }
        }
    );
    for (int round = 0; round < 3000; ++round)
    {
        shared.resource.bAlive = true;
        ASSERT_TRUE(embrHalIrqSlotSet(
            &slot, &kTwoCores.irq,
            [](void *pCtx)
            {
                auto *pShared  = static_cast<Shared *>(pCtx);
                pShared->bad  += pShared->resource.bAlive ? 0 : 1;
                pShared->resource.value++;
                pShared->pCalls->fetch_add(1);
            },
            &shared
        ));
        for (int i = 0; i < (round % 7) * 20; ++i)
        {
            std::this_thread::yield();
        }
        embrHalIrqSlotClear(&slot, &kTwoCores.irq);
        shared.resource.bAlive = false;
        shared.resource.value  = 0;
    }
    bStop = true;
    other.join();
    EXPECT_EQ(shared.bad, 0);
    EXPECT_GT(calls.load(), 100);
}
