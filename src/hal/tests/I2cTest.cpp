/**
 * @file I2cTest.cpp
 * @brief Unit, contract, exhaustive-interleaving, and two-thread TSan tests for
 *        `embr/hal/i2c.h`, `embr/hal/i2c_timing.h`, and `irq/i2c_fsm.h`.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "irq/i2c_fsm.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/i2c.h>
#include <embr/hal/i2c_timing.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace
{

/* ==== Constants =========================================================== */

constexpr uint32_t kStm32F4Clocks[] = {
    16000000U,
    42000000U,
    48000000U,
    50000000U,
};
constexpr uint32_t kStm32G4Clocks[] = {
    16000000U,
    48000000U,
    80000000U,
    170000000U,
};

/* ==== The Chip's Lock ===================================================== */

std::mutex g_chipLock; // NOLINT(readability-identifier-naming)

/** @brief embrHalChipLock() on the host, for the state of one controller. */
void
fsmLock
(
    const embrHalI2cFsm_t * /*pFsm*/
)
{
    g_chipLock.lock();
}

/** @brief embrHalChipUnlock(). */
void
fsmUnlock
(
    const embrHalI2cFsm_t * /*pFsm*/
)
{
    g_chipLock.unlock();
}

/* ==== Internal Types ====================================================== */

/** @brief Minimal fake I2C backend for interface contract tests. */
struct FakeI2cBackend
{
    int             transferCalls = 0;
    int             startCalls    = 0;
    int             cancelCalls   = 0;
    uint8_t         lastAddr      = 0U;
    uint16_t        lastTxLen     = 0U;
    uint16_t        lastRxLen     = 0U;
    uint32_t        lastTimeout   = 0U;
    embrHalStatus_t nextStatus    = EMBR_HAL_OK;

    embrHalI2c_t iface()
    {
        static const embrHalI2cOps_t kOps = {
            .transfer = &FakeI2cBackend::transfer,
            .start    = &FakeI2cBackend::start,
            .cancel   = &FakeI2cBackend::cancel,
        };
        embrHalI2c_t out{};
        out.pOps = &kOps;
        out.pCtx = this;
        return out;
    }

    static embrHalStatus_t transfer(
        void          *pCtx,
        uint8_t        address7,
        const uint8_t *pTx,
        uint16_t       txLen,
        uint8_t *pRx, // NOLINT(readability-non-const-parameter): the interface
        uint16_t rxLen,
        uint32_t timeoutMs
    )
    {
        (void)pTx;
        (void)pRx;
        auto *pSelf = static_cast<FakeI2cBackend *>(pCtx);
        pSelf->transferCalls++;
        pSelf->lastAddr    = address7;
        pSelf->lastTxLen   = txLen;
        pSelf->lastRxLen   = rxLen;
        pSelf->lastTimeout = timeoutMs;
        return pSelf->nextStatus;
    }

    static embrHalStatus_t start(
        void          *pCtx,
        uint8_t        address7,
        const uint8_t *pTx,
        uint16_t       txLen,
        uint8_t *pRx, // NOLINT(readability-non-const-parameter): the interface
        uint16_t rxLen
    )
    {
        (void)pTx;
        (void)pRx;
        auto *pSelf = static_cast<FakeI2cBackend *>(pCtx);
        pSelf->startCalls++;
        pSelf->lastAddr  = address7;
        pSelf->lastTxLen = txLen;
        pSelf->lastRxLen = rxLen;
        return pSelf->nextStatus;
    }

    static void cancel(
        void *pCtx
    )
    {
        static_cast<FakeI2cBackend *>(pCtx)->cancelCalls++;
    }
};

/** @brief Verifies STM32F4 CCR/TRISE against UM10204 Table 11 timing limits. */
void
expectValidStm32F4Timing
(
    uint32_t pclk1Hz,
    uint32_t maxHz
)
{
    embrHalI2cStm32F4Timing_t t{};
    ASSERT_TRUE(embrHalI2cComputeStm32F4Timing(pclk1Hz, maxHz, &t))
        << "pclk1=" << pclk1Hz << " maxHz=" << maxHz;

    EXPECT_EQ(t.freqMHz, pclk1Hz / 1000000U);
    EXPECT_LE(t.actualHz, maxHz);
    EXPECT_GT(t.actualHz, 0U);

    const bool     bFast  = (t.ccr & 0x8000U) != 0U;
    const bool     bDuty  = (t.ccr & 0x4000U) != 0U;
    const uint32_t ccrVal = t.ccr & 0x0FFFU;
    ASSERT_GT(ccrVal, 0U);

    uint64_t lowTicks  = 0U;
    uint64_t highTicks = 0U;
    if (!bFast)
    {
        EXPECT_LE(maxHz, EMBR_HAL_I2C_STD_MAX_HZ);
        EXPECT_GE(ccrVal, 4U);
        lowTicks  = ccrVal;
        highTicks = ccrVal;
    }
    else if (!bDuty)
    {
        lowTicks  = 2ULL * ccrVal;
        highTicks = ccrVal;
    }
    else
    {
        lowTicks  = 16ULL * ccrVal;
        highTicks = 9ULL * ccrVal;
    }

    if (lowTicks == 0U || highTicks == 0U)
    {
        FAIL() << "no clock at all";
    }
    const uint64_t tLowNs  = (lowTicks * 1000000000ULL) / pclk1Hz;
    const uint64_t tHighNs = (highTicks * 1000000000ULL) / pclk1Hz;
    const auto     recomputedHz =
        static_cast<uint32_t>(pclk1Hz / (lowTicks + highTicks));
    EXPECT_EQ(t.actualHz, recomputedHz);
    EXPECT_LE(recomputedHz, maxHz);

    if (maxHz <= EMBR_HAL_I2C_STD_MAX_HZ)
    {
        EXPECT_GE(tLowNs, 4700ULL);
        EXPECT_GE(tHighNs, 4000ULL);
        EXPECT_EQ(t.trise, (pclk1Hz / 1000000U) + 1U);
    }
    else
    {
        EXPECT_GE(tLowNs, 1300ULL);
        EXPECT_GE(tHighNs, 600ULL);
        EXPECT_EQ(t.trise, ((300U * (pclk1Hz / 1000000U)) / 1000U) + 1U);
    }
    EXPECT_LE(t.trise, 63U);
}

/** @brief Verifies STM32G4 TIMINGR against UM10204 Table 11 timing limits. */
void
expectValidStm32G4Timing
(
    uint32_t i2cClkHz,
    uint32_t maxHz
)
{
    embrHalI2cStm32G4Timing_t t{};
    ASSERT_TRUE(embrHalI2cComputeStm32G4Timing(i2cClkHz, maxHz, &t))
        << "clk=" << i2cClkHz << " maxHz=" << maxHz;

    EXPECT_LE(t.actualHz, maxHz);
    EXPECT_GT(t.actualHz, 0U);

    const uint64_t presc  = ((t.timingr >> 28U) & 0x0FU) + 1ULL;
    const uint64_t scldel = ((t.timingr >> 20U) & 0x0FU) + 1ULL;
    const uint64_t sclh   = ((t.timingr >> 8U) & 0xFFU) + 1ULL;
    const uint64_t scll   = (t.timingr & 0xFFU) + 1ULL;

    const uint64_t tLowNs    = (scll * presc * 1000000000ULL) / i2cClkHz;
    const uint64_t tHighNs   = (sclh * presc * 1000000000ULL) / i2cClkHz;
    const uint64_t tSclDelNs = (scldel * presc * 1000000000ULL) / i2cClkHz;
    const auto     recomputedHz =
        static_cast<uint32_t>(i2cClkHz / ((scll + sclh) * presc));
    EXPECT_EQ(t.actualHz, recomputedHz);
    EXPECT_LE(recomputedHz, maxHz);

    if (maxHz <= EMBR_HAL_I2C_STD_MAX_HZ)
    {
        EXPECT_GE(tLowNs, 4700ULL);
        EXPECT_GE(tHighNs, 4000ULL);
        EXPECT_GE(tSclDelNs, 1250ULL);
    }
    else if (maxHz <= EMBR_HAL_I2C_FAST_MAX_HZ)
    {
        EXPECT_GE(tLowNs, 1300ULL);
        EXPECT_GE(tHighNs, 600ULL);
        EXPECT_GE(tSclDelNs, 400ULL);
    }
    else
    {
        EXPECT_GE(tLowNs, 500ULL);
        EXPECT_GE(tHighNs, 260ULL);
        EXPECT_GE(tSclDelNs, 170ULL);
    }
}

/** @brief Helper that simulates one ISR completion firing on an FSM. */
bool
fireSimulatedIsr
(
    embrHalI2cFsm_t *pFsm,
    embrHalStatus_t  status
)
{
    embrHalI2cCompletion_t done{};
    fsmLock(pFsm);
    const bool bFinished = embrHalI2cFsmIsrFinishLocked(pFsm, status, &done);
    fsmUnlock(pFsm);
    if (bFinished && done.cb != nullptr)
    {
        done.cb(done.pCtx, done.status);
        fsmLock(pFsm);
        embrHalI2cFsmIsrAfterCbLocked(pFsm);
        fsmUnlock(pFsm);
    }
    return bFinished;
}

} // namespace

/* ==== Contract Tests ====================================================== */

TEST(
    HalI2cTest,
    InterfaceRejectsInvalidArguments
)
{
    FakeI2cBackend         fake;
    const embrHalI2c_t     bus = fake.iface();
    const embrHalI2c_t     unbound{};
    std::array<uint8_t, 4> buf{};

    EXPECT_EQ(
        embrHalI2cTransfer(nullptr, 0x76U, nullptr, 0U, nullptr, 0U, 10U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cTransfer(&unbound, 0x76U, nullptr, 0U, nullptr, 0U, 10U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cTransfer(&bus, 0x80U, nullptr, 0U, nullptr, 0U, 10U),
        EMBR_HAL_INVALID
    ) << "8-bit address rejected";
    EXPECT_EQ(
        embrHalI2cTransfer(&bus, 0x76U, nullptr, 1U, nullptr, 0U, 10U),
        EMBR_HAL_INVALID
    ) << "null TX buffer with non-zero length";
    EXPECT_EQ(
        embrHalI2cTransfer(&bus, 0x76U, nullptr, 0U, nullptr, 1U, 10U),
        EMBR_HAL_INVALID
    ) << "null RX buffer with non-zero length";

    EXPECT_EQ(
        embrHalI2cStart(nullptr, 0x76U, nullptr, 0U, nullptr, 0U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cStart(&unbound, 0x76U, nullptr, 0U, nullptr, 0U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cStart(&bus, 0x80U, nullptr, 0U, nullptr, 0U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cStart(&bus, 0x76U, nullptr, 2U, buf.data(), 2U),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalI2cStart(&bus, 0x76U, buf.data(), 2U, nullptr, 2U),
        EMBR_HAL_INVALID
    );

    embrHalI2cCancel(nullptr);
    embrHalI2cCancel(&unbound);
    EXPECT_EQ(fake.transferCalls, 0);
    EXPECT_EQ(fake.startCalls, 0);
    EXPECT_EQ(fake.cancelCalls, 0);
}

TEST(
    HalI2cTest,
    InterfaceForwardsProbeWriteReadCombinedAndCancel
)
{
    FakeI2cBackend         fake;
    const embrHalI2c_t     bus = fake.iface();
    std::array<uint8_t, 4> tx{1U, 2U, 3U, 4U};
    std::array<uint8_t, 4> rx{};

    // Probe (both lengths zero).
    EXPECT_EQ(
        embrHalI2cTransfer(&bus, 0x76U, nullptr, 0U, nullptr, 0U, 25U),
        EMBR_HAL_OK
    );
    EXPECT_EQ(fake.lastAddr, 0x76U);
    EXPECT_EQ(fake.lastTxLen, 0U);
    EXPECT_EQ(fake.lastRxLen, 0U);
    EXPECT_EQ(fake.lastTimeout, 25U);

    // Combined write + repeated-start read.
    fake.nextStatus = EMBR_HAL_NACK;
    EXPECT_EQ(
        embrHalI2cTransfer(&bus, 0x77U, tx.data(), 1U, rx.data(), 4U, 50U),
        EMBR_HAL_NACK
    );
    EXPECT_EQ(fake.lastAddr, 0x77U);
    EXPECT_EQ(fake.lastTxLen, 1U);
    EXPECT_EQ(fake.lastRxLen, 4U);

    fake.nextStatus = EMBR_HAL_OK;
    EXPECT_EQ(
        embrHalI2cStart(&bus, 0x76U, tx.data(), 2U, rx.data(), 3U), EMBR_HAL_OK
    );
    EXPECT_EQ(fake.startCalls, 1);

    embrHalI2cCancel(&bus);
    EXPECT_EQ(fake.cancelCalls, 1);
}

/* ==== Timing Unit Tests =================================================== */

TEST(
    HalI2cTimingTest,
    Stm32F4MeetsI2cSpecAcrossClocksAndModes
)
{
    for (const uint32_t pclk1 : kStm32F4Clocks)
    {
        for (const uint32_t maxHz :
             {10000U, 50000U, 100000U, 200000U, 350000U, 400000U})
        {
            expectValidStm32F4Timing(pclk1, maxHz);
        }
    }

    // Black Pill PCLK1 = 48 MHz exact checks.
    embrHalI2cStm32F4Timing_t t100{};
    ASSERT_TRUE(embrHalI2cComputeStm32F4Timing(48000000U, 100000U, &t100));
    EXPECT_EQ(t100.actualHz, 100000U);
    EXPECT_EQ(t100.ccr, 240U);
    EXPECT_EQ(t100.trise, 49U);

    embrHalI2cStm32F4Timing_t t400{};
    ASSERT_TRUE(embrHalI2cComputeStm32F4Timing(48000000U, 400000U, &t400));
    EXPECT_EQ(t400.actualHz, 400000U);

    // 50 MHz Fast mode selects DUTY=1 (16:9) for exact 400 kHz.
    embrHalI2cStm32F4Timing_t t50m{};
    ASSERT_TRUE(embrHalI2cComputeStm32F4Timing(50000000U, 400000U, &t50m));
    EXPECT_EQ(t50m.actualHz, 400000U);
    EXPECT_NE(t50m.ccr & 0x4000U, 0U);
}

TEST(
    HalI2cTimingTest,
    Stm32F4RejectsUnsupportedRatesAndClocks
)
{
    embrHalI2cStm32F4Timing_t t{};
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(48000000U, 0U, &t));
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(48000000U, 1000000U, &t))
        << "STM32F4 does not support Fast-mode Plus";
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(1000000U, 100000U, &t))
        << "PCLK1 < 2 MHz forbidden by RM0383";
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(3000000U, 400000U, &t))
        << "PCLK1 < 4 MHz forbidden for Fast mode";
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(51000000U, 100000U, &t))
        << "PCLK1 > 50 MHz forbidden on F411";
    EXPECT_FALSE(embrHalI2cComputeStm32F4Timing(48000000U, 100000U, nullptr));
}

TEST(
    HalI2cTimingTest,
    Stm32G4MeetsI2cSpecAcrossClocksAndModes
)
{
    for (const uint32_t clk : kStm32G4Clocks)
    {
        for (const uint32_t maxHz :
             {50000U, 100000U, 250000U, 400000U, 800000U, 1000000U})
        {
            expectValidStm32G4Timing(clk, maxHz);
        }
    }

    // WeAct STM32G474 PCLK1 = 170 MHz checks for 100k, 400k, 1M.
    embrHalI2cStm32G4Timing_t t{};
    ASSERT_TRUE(embrHalI2cComputeStm32G4Timing(170000000U, 100000U, &t));
    EXPECT_LE(t.actualHz, 100000U);
    EXPECT_GE(t.actualHz, 95000U);

    ASSERT_TRUE(embrHalI2cComputeStm32G4Timing(170000000U, 400000U, &t));
    EXPECT_EQ(t.actualHz, 400000U);

    ASSERT_TRUE(embrHalI2cComputeStm32G4Timing(170000000U, 1000000U, &t));
    EXPECT_EQ(t.actualHz, 1000000U);
}

TEST(
    HalI2cTimingTest,
    Stm32G4RejectsUnsupportedRatesAndClocks
)
{
    embrHalI2cStm32G4Timing_t t{};
    EXPECT_FALSE(embrHalI2cComputeStm32G4Timing(170000000U, 0U, &t));
    EXPECT_FALSE(embrHalI2cComputeStm32G4Timing(170000000U, 1000001U, &t));
    EXPECT_FALSE(embrHalI2cComputeStm32G4Timing(0U, 100000U, &t));
    EXPECT_FALSE(embrHalI2cComputeStm32G4Timing(170000000U, 100000U, nullptr));
}

/* ==== Exhaustive Concurrency Tests ======================================== */

TEST(
    HalI2cConcurrencyTest,
    CallbackChainingStartsNextTransfer100Times
)
{
    // Catches the bug where the FSM leaves mode == ACTIVE while invoking
    // doneCb, causing embrHalI2cStart() from inside doneCb to fail with BUSY.
    struct ChainCtx
    {
        embrHalI2cFsm_t *pFsm      = nullptr;
        int              remaining = 100;
        int              completed = 0;
        embrHalStatus_t  lastStart = EMBR_HAL_OK;
    };

    embrHalI2cFsm_t fsm{};
    ChainCtx        ctx{.pFsm = &fsm};
    auto const      cb = [](void *pRaw, embrHalStatus_t st)
    {
        EXPECT_EQ(st, EMBR_HAL_OK);
        auto *pC = static_cast<ChainCtx *>(pRaw);
        pC->completed++;
        pC->remaining--;
        if (pC->remaining > 0)
        {
            fsmLock(pC->pFsm);
            pC->lastStart = embrHalI2cFsmBeginAsyncLocked(
                pC->pFsm, 0x76U, nullptr, 0U, nullptr, 0U
            );
            fsmUnlock(pC->pFsm);
        }
    };

    embrHalI2cFsmInit(&fsm, cb, &ctx);
    fsmLock(&fsm);
    ASSERT_EQ(
        embrHalI2cFsmBeginAsyncLocked(&fsm, 0x76U, nullptr, 0U, nullptr, 0U),
        EMBR_HAL_OK
    );
    fsmUnlock(&fsm);

    for (int i = 0; i < 100; ++i)
    {
        ASSERT_TRUE(fireSimulatedIsr(&fsm, EMBR_HAL_OK));
        ASSERT_EQ(ctx.lastStart, EMBR_HAL_OK);
    }
    EXPECT_EQ(ctx.completed, 100);
    EXPECT_EQ(fsm.mode, EMBR_HAL_I2C_MODE_IDLE);
    EXPECT_EQ(fsm.inCallback, 0U);
}

TEST(
    HalI2cConcurrencyTest,
    IsrInjectedAtEveryStepOfCancelNeverFiresAfterCancel
)
{
    // Catches two bugs:
    // 1. An ISR arriving between BeginCancelLocked() and EndCancelLocked()
    //    must see CANCELLING and must NOT invoke doneCb.
    // 2. An ISR arriving after EndCancelLocked() (stale hardware flag) must
    //    see IDLE and must NOT invoke doneCb.
    for (int injectStep = 0; injectStep < 4; ++injectStep)
    {
        int             callbacks = 0;
        embrHalI2cFsm_t fsm{};
        auto const      cb = [](void *pRaw, embrHalStatus_t)
        {
            (*static_cast<int *>(pRaw))++;
        };
        embrHalI2cFsmInit(&fsm, cb, &callbacks);

        fsmLock(&fsm);
        ASSERT_EQ(
            embrHalI2cFsmBeginAsyncLocked(
                &fsm, 0x76U, nullptr, 0U, nullptr, 0U
            ),
            EMBR_HAL_OK
        );
        fsmUnlock(&fsm);

        if (injectStep == 0)
        {
            // Step 0: ISR fires BEFORE BeginCancelLocked() -> allowed once.
            EXPECT_TRUE(fireSimulatedIsr(&fsm, EMBR_HAL_OK));
            EXPECT_EQ(callbacks, 1);
        }

        // Cancel step 1: BeginCancelLocked.
        fsmLock(&fsm);
        embrHalI2cFsmBeginCancelLocked(&fsm);
        fsmUnlock(&fsm);

        if (injectStep == 1)
        {
            // Step 1: ISR fires AFTER BeginCancelLocked -> MUST be suppressed.
            EXPECT_FALSE(fireSimulatedIsr(&fsm, EMBR_HAL_OK));
            EXPECT_EQ(callbacks, 0);
        }

        // Cancel step 2: check callback active.
        fsmLock(&fsm);
        EXPECT_FALSE(embrHalI2cFsmIsCallbackActiveLocked(&fsm));
        fsmUnlock(&fsm);

        if (injectStep == 2)
        {
            // Step 2: ISR fires right before EndCancelLocked -> suppressed.
            EXPECT_FALSE(fireSimulatedIsr(&fsm, EMBR_HAL_OK));
            EXPECT_EQ(callbacks, 0);
        }

        // Cancel step 3: EndCancelLocked.
        fsmLock(&fsm);
        embrHalI2cFsmEndCancelLocked(&fsm);
        fsmUnlock(&fsm);

        if (injectStep == 3)
        {
            // Step 3: late ISR fires AFTER Cancel returned -> suppressed.
            EXPECT_FALSE(fireSimulatedIsr(&fsm, EMBR_HAL_OK));
            EXPECT_EQ(callbacks, 0);
        }

        // Bus must be free and usable after cancel.
        fsmLock(&fsm);
        EXPECT_EQ(
            embrHalI2cFsmBeginAsyncLocked(
                &fsm, 0x76U, nullptr, 0U, nullptr, 0U
            ),
            EMBR_HAL_OK
        );
        fsmUnlock(&fsm);
    }
}

TEST(
    HalI2cConcurrencyTest,
    CancelDuringActiveCallbackBlocksChainedRestart
)
{
    // Catches the SMP bug where Cancel() sets mode=IDLE immediately instead of
    // holding CANCELLING until inCallback==0: if doneCb on another core calls
    // Start() while Cancel() is waiting, Start() would wrongly succeed and
    // fire doneCb again after Cancel() returned.
    embrHalI2cFsm_t        fsm{};
    embrHalI2cCompletion_t done{};
    auto                   const dummyCb = [](void *, embrHalStatus_t) {};
    embrHalI2cFsmInit(&fsm, dummyCb, nullptr);

    fsmLock(&fsm);
    ASSERT_EQ(
        embrHalI2cFsmBeginAsyncLocked(&fsm, 0x76U, nullptr, 0U, nullptr, 0U),
        EMBR_HAL_OK
    );
    // Core 1 ISR finishes transfer and enters callback (inCallback == 1).
    ASSERT_TRUE(embrHalI2cFsmIsrFinishLocked(&fsm, EMBR_HAL_OK, &done));
    fsmUnlock(&fsm);

    // Core 0 calls Cancel() while Core 1 is inside doneCb.
    fsmLock(&fsm);
    embrHalI2cFsmBeginCancelLocked(&fsm);
    EXPECT_TRUE(embrHalI2cFsmIsCallbackActiveLocked(&fsm));
    fsmUnlock(&fsm);

    // Core 1's doneCb attempts to chain a new Start() -> MUST get BUSY.
    fsmLock(&fsm);
    EXPECT_EQ(
        embrHalI2cFsmBeginAsyncLocked(&fsm, 0x76U, nullptr, 0U, nullptr, 0U),
        EMBR_HAL_BUSY
    );
    fsmUnlock(&fsm);

    // Core 1 finishes doneCb.
    fsmLock(&fsm);
    embrHalI2cFsmIsrAfterCbLocked(&fsm);
    fsmUnlock(&fsm);

    // Core 0 observes inCallback == 0 and completes cancel.
    fsmLock(&fsm);
    EXPECT_FALSE(embrHalI2cFsmIsCallbackActiveLocked(&fsm));
    embrHalI2cFsmEndCancelLocked(&fsm);
    fsmUnlock(&fsm);

    EXPECT_EQ(fsm.mode, EMBR_HAL_I2C_MODE_IDLE);
}

/* ==== Two-Thread ThreadSanitizer Stress Test ============================== */

TEST(
    HalI2cConcurrencyTest,
    TwoThreadStartCancelAndOtherCoreIsrHasNoRaces
)
{
    // Catches data races and use-after-cancel bugs when an ISR on another core
    // (here a second thread) completes transfers and chains Start() from
    // inside doneCb while the task thread concurrently calls Start(), Cancel(),
    // and Transfer(). Verified under `host-tsan`.
    struct Shared
    {
        embrHalI2cFsm_t   fsm{};
        std::atomic<bool> bStop{false};
        std::atomic<bool> bAllowCb{false};
        std::atomic<int>  cbAfterCancel{0};
        std::atomic<int>  cbTotal{0};
        std::atomic<bool> bChain{false};
    };

    Shared     shared;
    auto const doneCb = [](void *pRaw, embrHalStatus_t)
    {
        auto *pS = static_cast<Shared *>(pRaw);
        pS->cbTotal.fetch_add(1, std::memory_order_relaxed);
        if (!pS->bAllowCb.load(std::memory_order_acquire))
        {
            pS->cbAfterCancel.fetch_add(1, std::memory_order_relaxed);
        }
        if (pS->bChain.load(std::memory_order_relaxed))
        {
            fsmLock(&pS->fsm);
            (void)embrHalI2cFsmBeginAsyncLocked(
                &pS->fsm, 0x76U, nullptr, 0U, nullptr, 0U
            );
            fsmUnlock(&pS->fsm);
        }
    };
    embrHalI2cFsmInit(&shared.fsm, doneCb, &shared);

    std::thread isrThread(
        [&shared]
        {
            while (!shared.bStop.load(std::memory_order_acquire))
            {
                (void)fireSimulatedIsr(&shared.fsm, EMBR_HAL_OK);
                std::this_thread::yield();
            }
        }
    );

    constexpr int kRounds = 400;
    for (int i = 0; i < kRounds; ++i)
    {
        shared.bChain.store((i % 2) == 0, std::memory_order_relaxed);
        shared.bAllowCb.store(true, std::memory_order_release);

        fsmLock(&shared.fsm);
        const embrHalStatus_t st = embrHalI2cFsmBeginAsyncLocked(
            &shared.fsm, 0x76U, nullptr, 0U, nullptr, 0U
        );
        fsmUnlock(&shared.fsm);
        ASSERT_EQ(st, EMBR_HAL_OK);

        // Let ISR thread run concurrently for a brief spin.
        if ((i % 3) == 0)
        {
            std::this_thread::yield();
        }

        // Cancel from task thread.
        fsmLock(&shared.fsm);
        embrHalI2cFsmBeginCancelLocked(&shared.fsm);
        while (embrHalI2cFsmIsCallbackActiveLocked(&shared.fsm))
        {
            fsmUnlock(&shared.fsm);
            std::this_thread::yield();
            fsmLock(&shared.fsm);
        }
        embrHalI2cFsmEndCancelLocked(&shared.fsm);
        fsmUnlock(&shared.fsm);

        // After cancel returns, callback MUST NOT run again until next Start.
        shared.bAllowCb.store(false, std::memory_order_release);
        std::this_thread::yield();

        // Also verify blocking transfer works cleanly right after cancel.
        fsmLock(&shared.fsm);
        ASSERT_EQ(embrHalI2cFsmBeginBlockingLocked(&shared.fsm), EMBR_HAL_OK);
        embrHalI2cFsmEndBlockingLocked(&shared.fsm);
        fsmUnlock(&shared.fsm);
    }

    shared.bStop.store(true, std::memory_order_release);
    isrThread.join();

    EXPECT_EQ(shared.cbAfterCancel.load(), 0)
        << "callback ran after Cancel() returned";
}
