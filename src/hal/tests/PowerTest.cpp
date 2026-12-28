/**
 * @file PowerTest.cpp
 * @brief embrHalSleep() (`irq/power.c`) on a chip whose time, pins and interrupts the test
 *        moves: how deep it goes, how long, what it says woke it, and that nothing which
 *        needs a clock ever loses it.
 */

/* ==== Application Includes ================================================ */
#include "FakeChip.h"
#include "FakeTick.h"

extern "C"
{
#include "irq/async_op.h"
#include "irq/power.h"
#include "irq/sleep_hold.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/power.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <vector>

namespace
{

using embr::hal::test::kTwoCores;
using embr::hal::test::nowMs;
using embr::hal::test::OtherCore;

/* ==== A Chip ============================================================== */

constexpr uint64_t kNever     = UINT64_MAX;
constexpr uint64_t kLeastUs   = 500U;
constexpr uint64_t kWakeUs    = 7U;   /**< What a wake-up takes on top. */
constexpr uint64_t kLatencyUs = 100U; /**< What it says that takes at worst. */

/** @brief Time in microseconds, and what happens when. */
struct Chip
{
    uint64_t us         = 0U; /**< Real time. */
    uint64_t pinAt      = kNever;
    uint64_t irqAt      = kNever;
    uint64_t timerAt    = kNever;
    uint64_t watchdogUs = kNever;
    uint64_t fedAt      = 0U;
    bool     bOffWorks  = true;
    bool     bLocked    = false;
    int      kicks      = 0;
    int      coreStops  = 0;
    uint64_t lateUs = 0U; /**< How much longer than it says a wake-up takes. */
    uint64_t latencyUs = kLatencyUs;
    uint64_t irqPhaseUs =
        0U; /**< When in a millisecond the tick's interrupt comes. */
    uint64_t kickUs = 0U; /**< What the program needs between two waits. */
    int holdAtKick  = 0; /**< An interrupt starts a transfer before this one. */
    uint64_t offForUs = 0U;
    int      offs     = 0;
    bool     bWasOff  = false;
    int      fasterThanOff =
        0; /**< So many times an interrupt comes before it is off. */
    std::vector<uint64_t> clockStops;
};

Chip chip;

/** @brief Whether any transfer runs, as the hardware would know. */
std::atomic<int> transfers{0};
std::atomic<int> killed{0};

uint32_t
lockChip()
{
    const uint32_t state = kTwoCores.lock();
    chip.bLocked         = true;
    return state;
}

void
unlockChip
(
    uint32_t state
)
{
    // The core that sleeps has the timers, and the clock that it counts itself.
    if (kTwoCores.core() == 0U && chip.us >= chip.timerAt)
    {
        // Its callback runs now, and nothing is due any more.
        chip.timerAt = kNever;
    }
    chip.bLocked = false;
    kTwoCores.unlock(state);
}

constexpr embrHalIrqPort_t kIrq = {
    .lock   = &lockChip,
    .unlock = &unlockChip,
    .core   = kTwoCores.core,
};

/** @brief Runs on to @p at. The tick counts it, as long as the clocks go. */
void
runTo
(
    uint64_t at
)
{
    nowMs   += static_cast<uint32_t>((at / 1000U) - (chip.us / 1000U));
    chip.us  = at;
}

} // namespace

constexpr embrHalPowerPort_t embrHalChipPowerPort = {
    .pIrq       = &kIrq,
    .pinCanWake = [](const embrHalWakePin_t *pPin, embrHalSleepLevel_t level)
    { return level != EMBR_HAL_SLEEP_OFF || pPin->bHigh; },
    .limits =
        [](embrHalSleepLevel_t, embrHalSleepLimits_t *pLimits)
    {
        *pLimits = {
            .leastUs            = static_cast<uint32_t>(kLeastUs),
            .latencyUs          = static_cast<uint32_t>(chip.latencyUs),
            .clockErrorPermille = 5U,
        };
        return true;
    },
    .mostUs =
        [](embrHalSleepLevel_t)
    {
        // Waking up takes time as well, and the watchdog doesn't wait for it.
        return chip.watchdogUs == kNever ? kNever : chip.watchdogUs - 100U;
    },
    .prepare     = [](const embrHalSleepConfig_t *) { return true; },
    .isPinActive = [](const embrHalWakePin_t *)
    { return chip.us >= chip.pinAt; },
    .stopCore =
        []
    {
        EXPECT_TRUE(chip.bLocked);
        chip.coreStops++;
        if (chip.kickUs != 0U && chip.coreStops > 1000)
        {
            ADD_FAILURE() << "it never gets on";
            nowMs += 1000000U;
            return;
        }
        const uint64_t tick =
            (((chip.us + 1000U - chip.irqPhaseUs) / 1000U) * 1000U) +
            chip.irqPhaseUs;
        runTo(std::max(chip.us, std::min({tick, chip.irqAt, chip.pinAt})));
        if (chip.us >= chip.irqAt)
        {
            chip.irqAt = kNever;
        }
    },
    .stopClocks =
        [](const embrHalSleepConfig_t *, uint64_t us, bool *pTimeUp)
    {
        EXPECT_TRUE(chip.bLocked);
        killed += transfers.load() != 0 ? 1 : 0;
        chip.clockStops.push_back(us);
        const uint64_t start = chip.us;
        const uint64_t end =
            us == kNever ? kNever : start + us + kWakeUs + chip.lateUs;
        chip.us = std::max(start, std::min({end, chip.irqAt, chip.pinAt}));
        EXPECT_LT(chip.us, kNever) << "it sleeps for ever";
        EXPECT_LE(chip.us - chip.fedAt, chip.watchdogUs)
            << "the watchdog bites";
        if (chip.us >= chip.irqAt)
        {
            chip.irqAt = kNever;
        }
        *pTimeUp = chip.us == end;
        nowMs    = static_cast<uint32_t>(chip.us / 1000U);
        return chip.us - start;
    },
    .nextTimerUs =
        []
    {
        return chip.timerAt == kNever
                   ? kNever
                   : std::max(chip.timerAt, chip.us) - chip.us;
    },
    .kick =
        []
    {
        chip.kicks++;
        runTo(chip.us + chip.kickUs);
        if (chip.kicks == chip.holdAtKick)
        {
            embrHalSleepAllowAtMost(EMBR_HAL_SLEEP_CORE);
        }
        chip.fedAt = chip.us;
    },
    .turnOff =
        [](const embrHalSleepConfig_t *, uint64_t us)
    {
        chip.offForUs = us;
        ++chip.offs;
        return chip.offs <= chip.fasterThanOff;
    },
    .lastWake =
        [](const embrHalSleepConfig_t *, embrHalSleepResult_t *pResult)
    {
        pResult->wokenBy = EMBR_HAL_WAKE_PIN;
        return chip.bWasOff;
    },
};

namespace
{

constexpr embrHalWakePin_t kPin = {
    .pin   = EMBR_HAL_PIN(3),
    .pull  = EMBR_HAL_GPIO_PULL_DOWN,
    .bHigh = true,
};

/** @brief Sleeps on a new chip that @p prepare has set up. */
class HalPowerTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        chip  = Chip{};
        nowMs = 0U;
        ASSERT_EQ(embrHalSleepClockHolds, 0U) << "left by another test";
        ASSERT_EQ(embrHalSleepPowerHolds, 0U);
    }

    embrHalSleepResult_t sleep(
        uint32_t            afterMs,
        bool                bPin    = false,
        embrHalSleepLevel_t deepest = EMBR_HAL_SLEEP_CLOCKS
    )
    {
        const embrHalSleepConfig_t config = {
            .deepest      = deepest,
            .wakeAfterMs  = afterMs,
            .pPins        = &kPin,
            .pinCount     = static_cast<uint8_t>(bPin ? 1U : 0U),
            .maxLatencyUs = m_maxLatencyUs,
            .pBackend     = nullptr,
            .isOver       = nullptr,
            .pCtx         = nullptr,
        };
        embrHalSleepResult_t result{};
        m_status = embrHalSleep(&config, &result);
        return result;
    }

    embrHalStatus_t m_status       = EMBR_HAL_ERROR;
    uint32_t        m_maxLatencyUs = 0U;
};

} // namespace

/* ==== Tests: What It Refuses ============================================== */

TEST_F(
    HalPowerTest,
    WhatCantWorkIsRefusedBeforeAnythingStops
)
{
    embrHalSleepConfig_t config{};
    config.deepest = EMBR_HAL_SLEEP_CLOCKS;
    EXPECT_EQ(embrHalSleep(nullptr, nullptr), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalSleep(&config, nullptr), EMBR_HAL_INVALID)
        << "nothing would wake it";
    config.pinCount = 1U;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_INVALID) << "no pins there";

    embrHalWakePin_t low = kPin;
    low.bHigh            = false;
    config.pPins         = &low;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_OK);
    config.deepest = EMBR_HAL_SLEEP_OFF;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_INVALID)
        << "this pin can't at that level";

    config.pPins       = &kPin;
    config.wakeAfterMs = 5000U;
    chip.watchdogUs    = 4000000U;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_INVALID)
        << "the watchdog would end it";
    config.wakeAfterMs = 0U;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_INVALID) << "for ever, too";
    config.wakeAfterMs = 3000U;
    EXPECT_EQ(embrHalSleepCheck(&config), EMBR_HAL_OK);
    EXPECT_TRUE(chip.clockStops.empty());
    EXPECT_EQ(chip.coreStops, 0);
}

/* ==== Tests: How Deep ===================================================== */

TEST_F(
    HalPowerTest,
    ItSleepsAsLongAsAskedAndSaysWhatWokeIt
)
{
    const embrHalSleepResult_t byTime = sleep(250U);
    EXPECT_EQ(m_status, EMBR_HAL_OK);
    EXPECT_EQ(byTime.level, EMBR_HAL_SLEEP_CLOCKS);
    EXPECT_EQ(byTime.wokenBy, EMBR_HAL_WAKE_TIME);
    EXPECT_EQ(byTime.sleptMs, 250U);
    EXPECT_EQ(chip.clockStops, std::vector<uint64_t>{250000U - kLatencyUs});
    EXPECT_GE(chip.us, 250000U) << "too early";
    EXPECT_LE(chip.us, 251000U) << "a tick late at most";

    chip.pinAt                       = chip.us + 40000U;
    const embrHalSleepResult_t byPin = sleep(250U, true);
    EXPECT_EQ(byPin.wokenBy, EMBR_HAL_WAKE_PIN);
    EXPECT_EQ(byPin.pins, 1U);
    EXPECT_EQ(byPin.sleptMs, 40U);

    const embrHalSleepResult_t again = sleep(250U, true);
    EXPECT_EQ(again.wokenBy, EMBR_HAL_WAKE_PIN) << "it still has its level";
    EXPECT_EQ(again.sleptMs, 0U);

    chip.pinAt = kNever;
    chip.irqAt = chip.us + 3000U;
    EXPECT_EQ(sleep(250U).wokenBy, EMBR_HAL_WAKE_IRQ);
}

TEST_F(
    HalPowerTest,
    ItStaysAwakeEnoughForWhoeverNeedsAClock
)
{
    embrHalSleepAllowAtMost(EMBR_HAL_SLEEP_CORE);
    embrHalSleepAllowAtMost(EMBR_HAL_SLEEP_CORE);
    EXPECT_EQ(sleep(250U).level, EMBR_HAL_SLEEP_CORE);
    embrHalSleepRelease(EMBR_HAL_SLEEP_CORE);
    const embrHalSleepResult_t held = sleep(250U);
    EXPECT_EQ(held.level, EMBR_HAL_SLEEP_CORE) << "one of two is left";
    EXPECT_EQ(held.wokenBy, EMBR_HAL_WAKE_IRQ) << "after a tick";
    EXPECT_TRUE(chip.clockStops.empty());
    embrHalSleepRelease(EMBR_HAL_SLEEP_CORE);
    EXPECT_EQ(sleep(250U).level, EMBR_HAL_SLEEP_CLOCKS);

    embrHalSleepAllowAtMost(EMBR_HAL_SLEEP_CLOCKS);
    EXPECT_EQ(
        sleep(250U, false, EMBR_HAL_SLEEP_OFF).level, EMBR_HAL_SLEEP_CLOCKS
    );
    EXPECT_EQ(chip.offForUs, 0U);
    embrHalSleepRelease(EMBR_HAL_SLEEP_CLOCKS);
    (void)sleep(250U, false, EMBR_HAL_SLEEP_OFF);
    EXPECT_EQ(chip.offForUs, 250000U);
    EXPECT_EQ(m_status, EMBR_HAL_ERROR) << "it is still here";
    chip.offs          = 0;
    chip.fasterThanOff = 3;
    (void)sleep(250U, false, EMBR_HAL_SLEEP_OFF);
    EXPECT_EQ(chip.offs, 4) << "an interrupt was faster three times";
}

TEST_F(
    HalPowerTest,
    AfterBeingOffTheProgramCanAskWhatWokeIt
)
{
    embrHalSleepResult_t result = {
        .level   = EMBR_HAL_SLEEP_CORE,
        .wokenBy = 0U,
        .pins    = 0U,
        .sleptMs = 7U,
    };
    EXPECT_FALSE(embrHalSleepLastWake(nullptr, &result));
    EXPECT_EQ(result.sleptMs, 7U) << "it was another reset";
    chip.bWasOff = true;
    EXPECT_FALSE(embrHalSleepLastWake(nullptr, nullptr));
    EXPECT_TRUE(embrHalSleepLastWake(nullptr, &result));
    EXPECT_EQ(result.level, EMBR_HAL_SLEEP_OFF);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_PIN);
    EXPECT_EQ(result.sleptMs, 0U);
}

TEST_F(
    HalPowerTest,
    WhatIsntWorthItOrTooSlowStaysAtTheCore
)
{
    chip.timerAt = 300U; // Sooner than it is worth
    EXPECT_EQ(sleep(250U).level, EMBR_HAL_SLEEP_CORE);
    chip.timerAt   = kNever;
    m_maxLatencyUs = 99U;
    EXPECT_EQ(sleep(250U).level, EMBR_HAL_SLEEP_CORE);
    m_maxLatencyUs = 100U;
    EXPECT_EQ(sleep(250U).level, EMBR_HAL_SLEEP_CLOCKS);
}

/** For the bug where an interrupt between the program's look and the sleep is slept through. */
TEST_F(
    HalPowerTest,
    ItAsksTheProgramRightBeforeItStops
)
{
    struct Program
    {
        bool bHappened     = true;
        int  asked         = 0;
        int  askedUnlocked = 0;
    } program;
    const auto isOver = [](void *pCtx)
    {
        auto &asked = *static_cast<Program *>(pCtx);
        asked.asked++;
        asked.askedUnlocked += chip.bLocked ? 0 : 1;
        return asked.bHappened;
    };
    embrHalSleepConfig_t config = {};
    config.deepest              = EMBR_HAL_SLEEP_CLOCKS;
    config.wakeAfterMs          = 250U;
    config.isOver               = isOver;
    config.pCtx                 = &program;

    embrHalSleepResult_t result = {};
    ASSERT_EQ(embrHalSleep(&config, &result), EMBR_HAL_OK);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_OVER);
    EXPECT_TRUE(chip.clockStops.empty());
    EXPECT_EQ(chip.coreStops, 0);

    program.bHappened = false;
    ASSERT_EQ(embrHalSleep(&config, &result), EMBR_HAL_OK);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_TIME);
    EXPECT_GE(result.sleptMs, 250U);
    EXPECT_GE(program.asked, 2);
    EXPECT_EQ(program.askedUnlocked, 0);
}

/** For the bug where a sleep never ends, as each millisecond turns over between two waits. */
TEST_F(
    HalPowerTest,
    MillisecondsBetweenTheWaitsCount
)
{
    chip.latencyUs  = 20000U; // So much is left for the core alone
    chip.irqPhaseUs = 300U;
    chip.kickUs     = 800U;
    const embrHalSleepResult_t result = sleep(250U);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_TIME);
    EXPECT_GT(chip.coreStops, 5);
    EXPECT_GE(chip.us, 250000U);
    EXPECT_LE(chip.us, 253000U);
}

/** For the bug where a chip turns itself off although its button is still pressed. */
TEST_F(
    HalPowerTest,
    APinThatHasItsLevelAlreadyStopsNothing
)
{
    chip.pinAt = 0U;
    for (const embrHalSleepLevel_t deepest :
         {EMBR_HAL_SLEEP_CORE, EMBR_HAL_SLEEP_CLOCKS, EMBR_HAL_SLEEP_OFF})
    {
        const embrHalSleepResult_t result = sleep(250U, true, deepest);
        EXPECT_EQ(m_status, EMBR_HAL_OK);
        EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_PIN);
        EXPECT_EQ(result.pins, 1U);
    }
    EXPECT_EQ(chip.coreStops, 0);
    EXPECT_TRUE(chip.clockStops.empty());
    EXPECT_EQ(chip.offForUs, 0U);
}

/* ==== Tests: Time ========================================================= */

TEST_F(
    HalPowerTest,
    ATimerWakesItInTime
)
{
    chip.timerAt                      = 30000U;
    const embrHalSleepResult_t result = sleep(250U);
    EXPECT_EQ(chip.clockStops, std::vector<uint64_t>{30000U - kLatencyUs});
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_IRQ);
    EXPECT_LE(chip.us, 30000U + 1000U);
}

/** For the bug where a timer that the chip woke too late for fires, and it sleeps on. */
TEST_F(
    HalPowerTest,
    ATimerThatWasDueMeanwhileReturnsToTheProgram
)
{
    chip.timerAt                      = 30000U;
    chip.lateUs                       = 8000U;
    const embrHalSleepResult_t result = sleep(250U);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_IRQ);
    EXPECT_EQ(chip.clockStops.size(), 1U);
}

/** For the bug where a watchdog that can't be stopped ends every long sleep. */
TEST_F(
    HalPowerTest,
    ALongSleepIsCutUpForTheWatchdog
)
{
    chip.watchdogUs                   = 400000U;
    chip.timerAt                      = kNever;
    const embrHalSleepConfig_t config = {
        .deepest      = EMBR_HAL_SLEEP_CLOCKS,
        .wakeAfterMs  = 1201U,
        .pPins        = nullptr,
        .pinCount     = 0U,
        .maxLatencyUs = 0U,
        .pBackend     = nullptr,
        .isOver       = nullptr,
        .pCtx         = nullptr,
    };
    embrHalSleepResult_t result{};
    ASSERT_EQ(embrHalSleep(&config, &result), EMBR_HAL_OK);
    EXPECT_GE(chip.clockStops.size(), 3U);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_TIME) << "and nothing in between";
    EXPECT_EQ(result.level, EMBR_HAL_SLEEP_CLOCKS);
    EXPECT_GE(chip.us, 1201000U);
    EXPECT_LE(chip.us, 1203000U);
    EXPECT_GE(chip.kicks, 3);
}

/** For the bug where the tick, during the wait for a slow crystal, ends the sleep. */
TEST_F(
    HalPowerTest,
    WhatIsLeftAfterAnEarlyWakeIsWaitedForToo
)
{
    chip.latencyUs                    = 5000U;
    const embrHalSleepResult_t result = sleep(250U);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_TIME);
    EXPECT_EQ(chip.clockStops, std::vector<uint64_t>{245000U});
    EXPECT_GE(chip.coreStops, 4) << "a tick each";
    EXPECT_GE(chip.us, 250000U);
    EXPECT_LE(chip.us, 251000U);
}

/** For the bug where a transfer that starts between two pieces keeps the caller waiting. */
TEST_F(
    HalPowerTest,
    ATransferBetweenTwoPiecesReturnsToTheProgram
)
{
    chip.watchdogUs                   = 400000U;
    chip.holdAtKick                   = 2;
    const embrHalSleepResult_t result = sleep(10000U);
    embrHalSleepRelease(EMBR_HAL_SLEEP_CORE);
    EXPECT_EQ(result.wokenBy, EMBR_HAL_WAKE_IRQ);
    EXPECT_EQ(chip.clockStops.size(), 1U);
    EXPECT_LE(result.sleptMs, 402U);
}

/* ==== Tests: Transfers and the Other Core ================================= */

/** For the bug where the clocks stop under a transfer that the other core just started. */
TEST_F(
    HalPowerTest,
    NoTransferLosesItsClock
)
{
    static constexpr embrHalAsyncPort_t kPort = {
        .pIrq = &kIrq,
        .start =
            [](void *, const void *)
        {
            transfers++;
            return true;
        },
        .isOver =
            [](void *, embrHalAsyncDone_t *)
        {
            const bool bOver = transfers.load() != 0;
            transfers        = 0;
            return bOver;
        },
        .stop = [](void *) { transfers = 0; },
    };
    embrHalAsyncOp_t op;
    embrHalAsyncOpInit(&op, &kPort, nullptr);
    killed = 0;
    std::atomic<int> started{0};
    int              deep = 0;
    {
        int             round = 0;
        const OtherCore other(
            [&]
            {
                started +=
                    embrHalAsyncOpStart(&op, nullptr) == EMBR_HAL_OK ? 1 : 0;
                if ((++round % 3) == 0)
                {
                    embrHalAsyncOpCancel(&op);
                }
                else
                {
                    embrHalAsyncOpInterrupt(&op);
                }
            }
        );
        for (int i = 0; i < 20000 || started.load() < 1000 || deep < 1000; ++i)
        {
            deep += sleep(1U).level == EMBR_HAL_SLEEP_CLOCKS ? 1 : 0;
            chip.clockStops.clear();
        }
    }
    EXPECT_EQ(killed.load(), 0) << "transfers that lost their clock";
    EXPECT_EQ(embrHalSleepClockHolds, 0U) << "somebody holds it for ever";
}
