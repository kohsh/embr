/**
 * @file DacTest.cpp
 * @brief Contract, exhaustive ISR-interleaving, and ThreadSanitizer
 *        concurrency tests for `embr/hal/dac.h`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/dac.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <thread>

namespace
{

/* ==== Internal Types ====================================================== */

class FakeDac
{
  public:
    void init(
        embrHalDacDoneFn_t cb,
        void              *pCtx
    )
    {
        embrHalDacStateInit(&state);
        doneCb         = cb;
        pDoneCtx       = pCtx;
        lastWrite      = 0U;
        startCount     = 0U;
        bLoop          = false;
        bInIsr         = false;
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    void fireDmaCompleteIsr()
    {
        if (!embrHalDacStateIsrEnter(&state))
        {
            return;
        }
        const bool bWasLoop = bLoop;
        bInIsr              = true;
        if (doneCb != nullptr)
        {
            doneCb(pDoneCtx);
        }
        bInIsr = false;
        (void)embrHalDacStateIsrExit(&state, bWasLoop);
    }

    embrHalDacObj_t    obj{};
    embrHalDacState_t  state{};
    embrHalDacDoneFn_t doneCb     = nullptr;
    void              *pDoneCtx   = nullptr;
    uint16_t           lastWrite  = 0U;
    uint32_t           startCount = 0U;
    bool               bLoop      = false;
    bool               bInIsr     = false;

  private:
    static embrHalStatus_t write(
        void    *pCtx,
        uint16_t value
    )
    {
        auto *pSelf = static_cast<FakeDac *>(pCtx);
        if (!embrHalDacStateIsIdle(&pSelf->state))
        {
            return EMBR_HAL_BUSY;
        }
        pSelf->lastWrite = value;
        return EMBR_HAL_OK;
    }

    static embrHalStatus_t start(
        void           *pCtx,
        const uint16_t *pValues,
        uint32_t        count,
        uint32_t        rateHz,
        bool            bLoop,
        bool            bFromIsr
    )
    {
        (void)pValues;
        (void)count;
        (void)rateHz;
        auto                 *pSelf = static_cast<FakeDac *>(pCtx);
        const embrHalStatus_t st =
            embrHalDacStateBeginStart(&pSelf->state, bFromIsr);
        if (st != EMBR_HAL_OK)
        {
            return st;
        }
        pSelf->bLoop = bLoop;
        pSelf->startCount++;
        return EMBR_HAL_OK;
    }

    static void cancel(
        void *pCtx
    )
    {
        auto      *pSelf = static_cast<FakeDac *>(pCtx);
        const bool bWait = embrHalDacStateCancelBegin(&pSelf->state);
        if (bWait)
        {
            embrHalDacStateCancelWait(&pSelf->state);
        }
        embrHalDacStateCancelEnd(&pSelf->state);
    }

    static bool inIsr(
        void *pCtx
    )
    {
        return static_cast<FakeDac *>(pCtx)->bInIsr;
    }

    static constexpr embrHalDacOps_t kOps = {
        .write  = &FakeDac::write,
        .start  = &FakeDac::start,
        .cancel = &FakeDac::cancel,
        .inIsr  = &FakeDac::inIsr,
    };
};

} // namespace

/* ==== Contract Tests ====================================================== */

TEST(
    HalDacTest,
    WriteStartChainingAndCancelContract
)
{
    static constexpr std::array<uint16_t, 4> kWave{0U, 21845U, 43690U, 65535U};

    struct ChainCtx
    {
        FakeDac *pDac      = nullptr;
        int      remaining = 0;
        int      calls     = 0;
    } ctx{};

    FakeDac dac;
    ctx.pDac      = &dac;
    ctx.remaining = 1;
    dac.init(
        [](void *pArg)
        {
            auto *pC = static_cast<ChainCtx *>(pArg);
            pC->calls++;
            if (pC->remaining > 0)
            {
                pC->remaining--;
                EXPECT_EQ(
                    embrHalDacStart(
                        &pC->pDac->obj.iface, kWave.data(),
                        static_cast<uint32_t>(kWave.size()), 32000U, false
                    ),
                    EMBR_HAL_OK
                );
            }
        },
        &ctx
    );

    // Invalid arguments rejected.
    EXPECT_EQ(embrHalDacWrite(nullptr, 100U), EMBR_HAL_INVALID);
    EXPECT_EQ(
        embrHalDacStart(&dac.obj.iface, nullptr, 4U, 1000U, false),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalDacStart(&dac.obj.iface, kWave.data(), 0U, 1000U, false),
        EMBR_HAL_INVALID
    );
    EXPECT_EQ(
        embrHalDacStart(&dac.obj.iface, kWave.data(), 4U, 0U, false),
        EMBR_HAL_INVALID
    );

    // Immediate write works when idle.
    EXPECT_EQ(embrHalDacWrite(&dac.obj.iface, 0xFFFFU), EMBR_HAL_OK);
    EXPECT_EQ(dac.lastWrite, 0xFFFFU);

    // Start one-shot; write and second start while running return BUSY.
    ASSERT_EQ(
        embrHalDacStart(
            &dac.obj.iface, kWave.data(), static_cast<uint32_t>(kWave.size()),
            32000U, false
        ),
        EMBR_HAL_OK
    );
    EXPECT_EQ(embrHalDacWrite(&dac.obj.iface, 0U), EMBR_HAL_BUSY);
    EXPECT_EQ(
        embrHalDacStart(
            &dac.obj.iface, kWave.data(), static_cast<uint32_t>(kWave.size()),
            32000U, false
        ),
        EMBR_HAL_BUSY
    );

    // First ISR chains the next transfer inside doneCb.
    dac.fireDmaCompleteIsr();
    EXPECT_EQ(ctx.calls, 1);
    EXPECT_EQ(dac.startCount, 2U);
    EXPECT_FALSE(embrHalDacStateIsIdle(&dac.state));

    // Second ISR completes without chaining -> back to IDLE.
    dac.fireDmaCompleteIsr();
    EXPECT_EQ(ctx.calls, 2);
    EXPECT_TRUE(embrHalDacStateIsIdle(&dac.state));
    EXPECT_EQ(embrHalDacWrite(&dac.obj.iface, 1234U), EMBR_HAL_OK);

    // Looping transfer stays active across ISR until Cancel().
    ASSERT_EQ(
        embrHalDacStart(
            &dac.obj.iface, kWave.data(), static_cast<uint32_t>(kWave.size()),
            32000U, true
        ),
        EMBR_HAL_OK
    );
    dac.fireDmaCompleteIsr();
    EXPECT_FALSE(embrHalDacStateIsIdle(&dac.state));
    embrHalDacCancel(&dac.obj.iface);
    EXPECT_TRUE(embrHalDacStateIsIdle(&dac.state));
    EXPECT_EQ(embrHalDacWrite(&dac.obj.iface, 4321U), EMBR_HAL_OK);
}

/* ==== Exhaustive Step-by-Step ISR Interleaving Tests ====================== */

/**
 * Catches two races in the DAC state machine:
 * 1) Cancel arriving while the completion ISR is inside `doneCb` (including
 *    when `doneCb` attempts to chain a new Start) must wait for `IsrExit`,
 *    reject or override the chained start, and finish cleanly in IDLE.
 * 2) In looping mode, `IsrExit` must not resurrect `RUNNING` after `Cancel`
 *    has already run.
 */
TEST(
    HalDacTest,
    ExhaustiveCancelVsIsrAndCallbackChainInterleavings
)
{
    // Interleaving A: CancelBegin before IsrEnter -> IsrEnter must skip doneCb.
    {
        embrHalDacState_t st{};
        embrHalDacStateInit(&st);
        ASSERT_EQ(embrHalDacStateBeginStart(&st, false), EMBR_HAL_OK);
        EXPECT_FALSE(embrHalDacStateCancelBegin(&st));
        EXPECT_FALSE(embrHalDacStateIsrEnter(&st));
        embrHalDacStateCancelEnd(&st);
        EXPECT_TRUE(embrHalDacStateIsIdle(&st));
    }

    // Interleaving B: IsrEnter -> CancelBegin -> doneCb tries to chain Start
    // (must get EMBR_HAL_CANCELLED) -> IsrExit -> CancelWait -> CancelEnd.
    {
        embrHalDacState_t st{};
        embrHalDacStateInit(&st);
        ASSERT_EQ(embrHalDacStateBeginStart(&st, false), EMBR_HAL_OK);
        ASSERT_TRUE(embrHalDacStateIsrEnter(&st));
        EXPECT_TRUE(embrHalDacStateCancelBegin(&st));
        EXPECT_EQ(embrHalDacStateBeginStart(&st, true), EMBR_HAL_CANCELLED);
        EXPECT_FALSE(embrHalDacStateIsrExit(&st, false));
        embrHalDacStateCancelWait(&st);
        embrHalDacStateCancelEnd(&st);
        EXPECT_TRUE(embrHalDacStateIsIdle(&st));
    }

    // Interleaving C: IsrEnter -> doneCb chains Start BEFORE CancelBegin ->
    // CancelBegin sees IN_ISR -> IsrExit sees CANCELING and publishes CANCELING
    // (not RUNNING!) -> CancelWait -> CancelEnd leaves state IDLE.
    {
        embrHalDacState_t st{};
        embrHalDacStateInit(&st);
        ASSERT_EQ(embrHalDacStateBeginStart(&st, false), EMBR_HAL_OK);
        ASSERT_TRUE(embrHalDacStateIsrEnter(&st));
        ASSERT_EQ(embrHalDacStateBeginStart(&st, true), EMBR_HAL_OK);
        EXPECT_TRUE(embrHalDacStateCancelBegin(&st));
        EXPECT_FALSE(embrHalDacStateIsrExit(&st, true));
        embrHalDacStateCancelWait(&st);
        embrHalDacStateCancelEnd(&st);
        EXPECT_TRUE(embrHalDacStateIsIdle(&st));
    }
}

/* ==== Two-Thread ThreadSanitizer (host-tsan) Concurrency Test ============= */

/**
 * Catches cross-core callback-after-cancel races and looping `IsrExit` vs
 * `Cancel` races under ThreadSanitizer (`host-tsan`).
 */
TEST(
    HalDacTest,
    TwoThreadCancelQuiescesLoopingIsrPassesTsan
)
{
    for (int round = 0; round < 200; ++round)
    {
        embrHalDacState_t st{};
        embrHalDacStateInit(&st);
        ASSERT_EQ(embrHalDacStateBeginStart(&st, false), EMBR_HAL_OK);

        std::atomic<bool> irqEnabled{true};
        std::atomic<bool> afterCancel{false};
        std::atomic<int>  cbAfterCancel{0};

        std::thread isrThread(
            [&]()
            {
                while (irqEnabled.load(std::memory_order_acquire))
                {
                    if (embrHalDacStateIsrEnter(&st))
                    {
                        if (afterCancel.load(std::memory_order_acquire))
                        {
                            cbAfterCancel.fetch_add(
                                1, std::memory_order_relaxed
                            );
                        }
                        (void)embrHalDacStateIsrExit(&st, true);
                    }
                }
            }
        );

        std::this_thread::yield();
        irqEnabled.store(false, std::memory_order_release);
        if (embrHalDacStateCancelBegin(&st))
        {
            embrHalDacStateCancelWait(&st);
        }
        embrHalDacStateCancelEnd(&st);
        afterCancel.store(true, std::memory_order_release);

        isrThread.join();
        EXPECT_EQ(cbAfterCancel.load(), 0) << "round=" << round;
        EXPECT_TRUE(embrHalDacStateIsIdle(&st)) << "round=" << round;
    }
}
