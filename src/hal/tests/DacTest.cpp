/**
 * @file DacTest.cpp
 * @brief `embr/hal/dac.h`: what it refuses, and starting the next waveform from the
 *        callback. AsyncGateTest.cpp has the races.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "../irq/async_gate.h"
}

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
        gate           = {};
        doneCb         = cb;
        pDoneCtx       = pCtx;
        lastWrite      = 0U;
        startCount     = 0U;
        bLoop          = false;
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    void fireDmaCompleteIsr()
    {
        const bool bCall =
            bLoop ? embrHalAsyncPass(&gate) : embrHalAsyncFinish(&gate);
        if (bCall && doneCb != nullptr)
        {
            doneCb(pDoneCtx);
        }
        if (bCall)
        {
            embrHalAsyncCalledBack(&gate);
        }
    }

    embrHalDacObj_t    obj{};
    embrHalAsyncGate_t gate{};
    embrHalDacDoneFn_t doneCb     = nullptr;
    void              *pDoneCtx   = nullptr;
    uint16_t           lastWrite  = 0U;
    uint32_t           startCount = 0U;
    bool               bLoop      = false;

  private:
    static embrHalStatus_t write(
        void    *pCtx,
        uint16_t value
    )
    {
        auto *pSelf = static_cast<FakeDac *>(pCtx);
        if (pSelf->gate.mode != EMBR_HAL_ASYNC_IDLE)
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
        bool            bLoop
    )
    {
        (void)pValues;
        (void)count;
        (void)rateHz;
        auto *pSelf = static_cast<FakeDac *>(pCtx);
        if (!embrHalAsyncBegin(&pSelf->gate, EMBR_HAL_ASYNC_RUNNING))
        {
            return EMBR_HAL_BUSY;
        }
        pSelf->bLoop = bLoop;
        pSelf->startCount++;
        return EMBR_HAL_OK;
    }

    static void cancel(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeDac *>(pCtx);
        if (embrHalAsyncCancelBegin(&pSelf->gate))
        {
            embrHalAsyncCancelEnd(&pSelf->gate);
        }
    }

    static constexpr embrHalDacOps_t kOps = {
        .write  = &FakeDac::write,
        .start  = &FakeDac::start,
        .cancel = &FakeDac::cancel,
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
    EXPECT_EQ(dac.gate.mode, EMBR_HAL_ASYNC_RUNNING);

    // Second ISR completes without chaining -> back to IDLE.
    dac.fireDmaCompleteIsr();
    EXPECT_EQ(ctx.calls, 2);
    EXPECT_EQ(dac.gate.mode, EMBR_HAL_ASYNC_IDLE);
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
    EXPECT_EQ(dac.gate.mode, EMBR_HAL_ASYNC_RUNNING);
    embrHalDacCancel(&dac.obj.iface);
    EXPECT_EQ(dac.gate.mode, EMBR_HAL_ASYNC_IDLE);
    EXPECT_EQ(embrHalDacWrite(&dac.obj.iface, 4321U), EMBR_HAL_OK);
}
