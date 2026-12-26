/**
 * @file CanTest.cpp
 * @brief Unit, contract, exhaustive ISR-interleaving, and ThreadSanitizer
 *        concurrency tests for `embr/hal/can.h`.
 */

/* ==== Application Includes ================================================ */
extern "C"
{
#include "irq/can_irq.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/can.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace
{

/* ==== Constants =========================================================== */

constexpr embrHalCanTimingLimits_t kStm32FdcanNominal = {
    .brpMin   = 1U,
    .brpMax   = 512U,
    .brpStep  = 1U,
    .tseg1Min = 1U,
    .tseg1Max = 256U,
    .tseg2Min = 1U,
    .tseg2Max = 128U,
    .sjwMax   = 128U,
};

constexpr embrHalCanTimingLimits_t kStm32FdcanData = {
    .brpMin   = 1U,
    .brpMax   = 32U,
    .brpStep  = 1U,
    .tseg1Min = 1U,
    .tseg1Max = 32U,
    .tseg2Min = 1U,
    .tseg2Max = 16U,
    .sjwMax   = 16U,
};

constexpr embrHalCanTimingLimits_t kEspTwai = {
    .brpMin   = 2U,
    .brpMax   = 32768U,
    .brpStep  = 2U,
    .tseg1Min = 1U,
    .tseg1Max = 16U,
    .tseg2Min = 1U,
    .tseg2Max = 8U,
    .sjwMax   = 4U,
};

/* ==== Helper Functions ==================================================== */

void
verifyTiming
(
    uint32_t                        clockHz,
    uint32_t                        bitrate,
    const embrHalCanTimingLimits_t &limits
)
{
    embrHalCanBitTiming_t t{};
    ASSERT_TRUE(embrHalCanCalcTiming(clockHz, bitrate, &limits, &t))
        << "clock=" << clockHz << " bitrate=" << bitrate;
    const uint32_t tq = 1U + t.tseg1 + t.tseg2;
    EXPECT_EQ(static_cast<uint64_t>(t.brp) * tq * bitrate, clockHz)
        << "bitrate must be exact";
    EXPECT_GE(t.brp, limits.brpMin);
    EXPECT_LE(t.brp, limits.brpMax);
    EXPECT_EQ((t.brp - limits.brpMin) % limits.brpStep, 0U);
    EXPECT_GE(t.tseg1, limits.tseg1Min);
    EXPECT_LE(t.tseg1, limits.tseg1Max);
    EXPECT_GE(t.tseg2, limits.tseg2Min);
    EXPECT_LE(t.tseg2, limits.tseg2Max);
    EXPECT_GE(t.sjw, 1U);
    EXPECT_LE(t.sjw, limits.sjwMax);
    EXPECT_LE(t.sjw, t.tseg2);

    const double sp =
        (100.0 * static_cast<double>(1U + t.tseg1)) / static_cast<double>(tq);
    EXPECT_GE(sp, 75.0) << "sample point too early: " << sp;
    EXPECT_LE(sp, 92.0) << "sample point too late: " << sp;
}

embrHalCanFrame_t
makeSeqFrame
(
    uint32_t seq
)
{
    embrHalCanFrame_t f{};
    f.id      = 0x100U + (seq & 0xFFU);
    f.len     = 8U;
    f.data[0] = static_cast<uint8_t>(seq & 0xFFU);
    f.data[1] = static_cast<uint8_t>((seq >> 8U) & 0xFFU);
    f.data[2] = static_cast<uint8_t>((seq >> 16U) & 0xFFU);
    f.data[3] = static_cast<uint8_t>((seq >> 24U) & 0xFFU);
    f.data[4] = static_cast<uint8_t>(~f.data[0]);
    f.data[5] = static_cast<uint8_t>(~f.data[1]);
    f.data[6] = static_cast<uint8_t>(~f.data[2]);
    f.data[7] = static_cast<uint8_t>(~f.data[3]);
    return f;
}

uint32_t
readSeqFrame
(
    const embrHalCanFrame_t &f
)
{
    return static_cast<uint32_t>(f.data[0]) |
           (static_cast<uint32_t>(f.data[1]) << 8U) |
           (static_cast<uint32_t>(f.data[2]) << 16U) |
           (static_cast<uint32_t>(f.data[3]) << 24U);
}

class FakeCan
{
  public:
    void init(
        bool bSupportsFd,
        bool bFdEnabled
    )
    {
        embrHalCanRxRingInit(&rxRing);
        embrHalCanIrqGateInit(&gate);
        state                 = EMBR_HAL_CAN_STATE_ACTIVE;
        sentCount             = 0U;
        recoverCalls          = 0U;
        stopped               = false;
        obj.iface.pOps        = &kOps;
        obj.iface.pCtx        = this;
        obj.iface.bSupportsFd = bSupportsFd;
        obj.iface.bFdEnabled  = bFdEnabled;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    embrHalCanObj_t     obj{};
    embrHalCanRxRing_t  rxRing{};
    embrHalCanIrqGate_t gate{};
    embrHalCanState_t   state        = EMBR_HAL_CAN_STATE_ACTIVE;
    uint32_t            sentCount    = 0U;
    uint32_t            recoverCalls = 0U;
    bool                stopped      = false;

  private:
    static embrHalStatus_t send(
        void                    *pCtx,
        const embrHalCanFrame_t *pFrame,
        uint32_t                 timeoutMs
    )
    {
        (void)pFrame;
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeCan *>(pCtx);
        pSelf->sentCount++;
        return EMBR_HAL_OK;
    }

    static embrHalStatus_t receive(
        void              *pCtx,
        embrHalCanFrame_t *pFrame,
        uint32_t           timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeCan *>(pCtx);
        return embrHalCanRxRingPop(&pSelf->rxRing, pFrame) ? EMBR_HAL_OK
                                                           : EMBR_HAL_TIMEOUT;
    }

    static uint32_t takeLost(
        void *pCtx
    )
    {
        return embrHalCanRxRingTakeLost(&static_cast<FakeCan *>(pCtx)->rxRing);
    }

    static embrHalCanState_t getState(
        void *pCtx
    )
    {
        return static_cast<FakeCan *>(pCtx)->state;
    }

    static embrHalStatus_t recover(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeCan *>(pCtx);
        pSelf->recoverCalls++;
        pSelf->state = EMBR_HAL_CAN_STATE_ACTIVE;
        return EMBR_HAL_OK;
    }

    static void stop(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<FakeCan *>(pCtx);
        embrHalCanIrqGateStop(&pSelf->gate);
        pSelf->stopped = true;
    }

    static constexpr embrHalCanOps_t kOps = {
        .send     = &FakeCan::send,
        .receive  = &FakeCan::receive,
        .takeLost = &FakeCan::takeLost,
        .getState = &FakeCan::getState,
        .recover  = &FakeCan::recover,
        .stop     = &FakeCan::stop,
    };
};

} // namespace

/* ==== Unit Tests: Frame Validation, DLC, Filter & Bit Timing ============== */

TEST(
    HalCanTest,
    ValidatesClassicAndFdFramesAndLengths
)
{
    embrHalCanFrame_t f{};
    f.id  = 0x123U;
    f.len = 8U;
    EXPECT_EQ(embrHalCanValidateFrame(&f, false, false), EMBR_HAL_OK);

    // Classic ID out of range.
    f.id = 0x800U;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);
    f.bExtended = true;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_OK);
    f.id = 0x20000000U;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);

    // Classic frame cannot have length > 8 or BRS.
    f.id        = 0x100U;
    f.bExtended = false;
    f.len       = 9U;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);
    f.len            = 8U;
    f.bBitRateSwitch = true;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);

    // FD on classic-only controller (ESP32) gives EMBR_HAL_UNSUPPORTED;
    // FD on FD controller without dataBitrate gives EMBR_HAL_INVALID.
    f.bFd = true;
    f.len = 64U;
    EXPECT_EQ(embrHalCanValidateFrame(&f, false, false), EMBR_HAL_UNSUPPORTED);
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, false), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_OK);

    // Remote FD frame is illegal.
    f.bRemote = true;
    EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);
    f.bRemote = false;

    // Only 0..8, 12, 16, 20, 24, 32, 48, 64 are valid FD lengths.
    const std::array<uint8_t, 7> kValidLong{12U, 16U, 20U, 24U, 32U, 48U, 64U};
    for (uint8_t const len : kValidLong)
    {
        uint8_t dlc = 0U;
        ASSERT_TRUE(embrHalCanLenToDlc(len, true, &dlc));
        EXPECT_EQ(embrHalCanDlcToLen(dlc, true), len);
        f.len = len;
        EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_OK);
    }
    const std::array<uint8_t, 7> kInvalidLong{9U, 10U, 11U, 13U, 15U, 33U, 65U};
    for (uint8_t const len : kInvalidLong)
    {
        f.len = len;
        EXPECT_EQ(embrHalCanValidateFrame(&f, true, true), EMBR_HAL_INVALID);
    }
}

TEST(
    HalCanTest,
    BitTimingExactForAllChipsAndRefusesImpossibleRates
)
{
    const std::array<uint32_t, 4> kNominalRates{
        125000U,
        250000U,
        500000U,
        1000000U,
    };
    const std::array<uint32_t, 4> kDataRates{
        2000000U,
        4000000U,
        5000000U,
        8000000U,
    };

    // STM32G474 FDCAN at 80 MHz and 160 MHz: all nominal and data rates exact.
    for (uint32_t const clk : {80000000U, 160000000U})
    {
        for (uint32_t const rate : kNominalRates)
        {
            verifyTiming(clk, rate, kStm32FdcanNominal);
        }
        for (uint32_t const rate : kDataRates)
        {
            verifyTiming(clk, rate, kStm32FdcanData);
        }
    }

    // STM32G474 FDCAN at 170 MHz (WeAct G474 default PCLK1): 125k/250k/500k/1M
    // and 2M/5M are exact; 4M and 8M do not divide 170 MHz and must be refused.
    for (uint32_t const rate : kNominalRates)
    {
        verifyTiming(170000000U, rate, kStm32FdcanNominal);
    }
    verifyTiming(170000000U, 2000000U, kStm32FdcanData);
    verifyTiming(170000000U, 5000000U, kStm32FdcanData);
    embrHalCanBitTiming_t bad{};
    EXPECT_FALSE(
        embrHalCanCalcTiming(170000000U, 4000000U, &kStm32FdcanData, &bad)
    );
    EXPECT_FALSE(
        embrHalCanCalcTiming(170000000U, 8000000U, &kStm32FdcanData, &bad)
    );

    // ESP32-P4 TWAI (40 MHz XTAL) and ESP32-S3 TWAI (80 MHz APB): all classic rates.
    for (uint32_t const clk : {40000000U, 80000000U})
    {
        for (uint32_t const rate : kNominalRates)
        {
            verifyTiming(clk, rate, kEspTwai);
        }
        EXPECT_FALSE(embrHalCanCalcTiming(clk, 333333U, &kEspTwai, &bad));
        EXPECT_FALSE(embrHalCanCalcTiming(clk, 7000000U, &kEspTwai, &bad));
        // Exceeds max possible rate (min total ticks = brpMin * minTq = 2 * 3 = 6).
        EXPECT_FALSE(embrHalCanCalcTiming(clk, clk / 4U, &kEspTwai, &bad));
    }
}

TEST(
    HalCanTest,
    ContractWrappersValidateArgumentsAndDispatch
)
{
    FakeCan can;
    can.init(false, false);

    embrHalCanFrame_t fd{};
    fd.id  = 0x100U;
    fd.bFd = true;
    fd.len = 16U;
    EXPECT_EQ(embrHalCanSend(&can.obj.iface, &fd, 10U), EMBR_HAL_UNSUPPORTED);
    EXPECT_EQ(can.sentCount, 0U);

    embrHalCanFrame_t const classic = makeSeqFrame(42U);
    EXPECT_EQ(embrHalCanSend(&can.obj.iface, &classic, 10U), EMBR_HAL_OK);
    EXPECT_EQ(can.sentCount, 1U);

    embrHalCanFrame_t rx{};
    EXPECT_EQ(embrHalCanReceive(&can.obj.iface, &rx, 0U), EMBR_HAL_TIMEOUT);
    EXPECT_TRUE(embrHalCanRxRingPushIsr(&can.rxRing, &classic));
    EXPECT_EQ(embrHalCanReceive(&can.obj.iface, &rx, 0U), EMBR_HAL_OK);
    EXPECT_EQ(readSeqFrame(rx), 42U);

    can.state = EMBR_HAL_CAN_STATE_BUS_OFF;
    EXPECT_EQ(embrHalCanGetState(&can.obj.iface), EMBR_HAL_CAN_STATE_BUS_OFF);
    EXPECT_EQ(embrHalCanRecover(&can.obj.iface), EMBR_HAL_OK);
    EXPECT_EQ(embrHalCanGetState(&can.obj.iface), EMBR_HAL_CAN_STATE_ACTIVE);

    embrHalCanStop(&can.obj.iface);
    EXPECT_TRUE(can.stopped);
    EXPECT_EQ(embrHalCanSend(nullptr, &classic, 0U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalCanReceive(&can.obj.iface, nullptr, 0U), EMBR_HAL_INVALID);
}

/* ==== Exhaustive Step-by-Step ISR Interleaving Tests ====================== */

/**
 * Catches premature slot reuse / torn-read bugs in the RX ring: if `PopCommit`
 * advanced `tail` before `PopCopy` finished (or if `PushIsr` wrote the slot
 * being read), injecting a burst of ISR pushes between `PopBegin`, `PopCopy`,
 * and `PopCommit` when the ring is full would overwrite the frame mid-copy.
 */
TEST(
    HalCanTest,
    ExhaustiveIsrInjectedAtEveryStepOfRxPop
)
{
    for (int injectPoint = 0; injectPoint < 3; ++injectPoint)
    {
        embrHalCanRxRing_t ring{};
        embrHalCanRxRingInit(&ring);

        // Fill the ring completely to expose any off-by-one overwrite when full.
        uint32_t nextPush = 0U;
        for (uint32_t i = 0U; i < EMBR_HAL_CAN_RX_RING_CAPACITY; ++i)
        {
            const embrHalCanFrame_t f = makeSeqFrame(nextPush++);
            ASSERT_TRUE(embrHalCanRxRingPushIsr(&ring, &f));
        }

        uint32_t          tail = 0U;
        embrHalCanFrame_t out{};
        auto const        injectBurst = [&]
        {
            for (int k = 0; k < 4; ++k)
            {
                const embrHalCanFrame_t f = makeSeqFrame(nextPush++);
                (void)embrHalCanRxRingPushIsr(&ring, &f);
            }
        };

        if (injectPoint == 0)
        {
            injectBurst();
        }
        ASSERT_TRUE(embrHalCanRxRingPopBegin(&ring, &tail));
        if (injectPoint == 1)
        {
            // Ring is still full until PopCommit runs, so ISR pushes must drop
            // rather than overwrite slot `tail` before PopCopy reads it.
            injectBurst();
        }
        embrHalCanRxRingPopCopy(&ring, tail, &out);
        if (injectPoint == 2)
        {
            injectBurst();
        }
        embrHalCanRxRingPopCommit(&ring, tail);

        // First popped frame must remain intact (seq 0) with exact complement bytes.
        EXPECT_EQ(readSeqFrame(out), 0U) << "injectPoint=" << injectPoint;
        EXPECT_EQ(out.data[4], 0xFFU);

        // Drain the rest and verify received + lost == total pushed.
        uint32_t received = 1U;
        while (embrHalCanRxRingPop(&ring, &out))
        {
            EXPECT_EQ(readSeqFrame(out), received);
            received++;
        }
        const uint32_t lost = embrHalCanRxRingTakeLost(&ring);
        EXPECT_EQ(received + lost, nextPush) << "injectPoint=" << injectPoint;
    }
}

/**
 * Catches the lost-counter reset race: a naive `lost = 0` after reading `lost`
 * erases any frame dropped by an ISR between the read and the reset. Injecting
 * an ISR drop between `TakeLostRead` and `TakeLostCommit` must preserve the new
 * drop for the next `TakeLost` call.
 */
TEST(
    HalCanTest,
    ExhaustiveIsrDropDuringTakeLostIsNeverErased
)
{
    embrHalCanRxRing_t ring{};
    embrHalCanRxRingInit(&ring);

    embrHalCanRxRingNoteLostIsr(&ring);
    embrHalCanRxRingNoteLostIsr(&ring);

    uint32_t       snapshot = 0U;
    const uint32_t first    = embrHalCanRxRingTakeLostRead(&ring, &snapshot);
    EXPECT_EQ(first, 2U);

    // Inject two ISR drops right between Read and Commit.
    embrHalCanRxRingNoteLostIsr(&ring);
    embrHalCanRxRingNoteLostIsr(&ring);

    embrHalCanRxRingTakeLostCommit(&ring, snapshot);

    // The two drops that arrived mid-TakeLost must still be reported.
    EXPECT_EQ(embrHalCanRxRingTakeLost(&ring), 2U);
    EXPECT_EQ(embrHalCanRxRingTakeLost(&ring), 0U);
}

/**
 * Catches callback-after-stop races on a single or dual-core chip: checks every
 * interleaving of `IrqGateEnter`/`Exit` against `StopBegin`/`StopWait`.
 */
TEST(
    HalCanTest,
    ExhaustiveStopGateInterleavings
)
{
    // Case 1: StopBegin runs before ISR enters -> Enter must reject callback.
    {
        embrHalCanIrqGate_t gate{};
        embrHalCanIrqGateInit(&gate);
        EXPECT_FALSE(embrHalCanIrqGateStopBegin(&gate));
        EXPECT_FALSE(embrHalCanIrqGateEnter(&gate));
    }

    // Case 2: ISR enters before StopBegin -> StopBegin tells task to wait;
    // once ISR calls Exit, StopWait completes cleanly.
    {
        embrHalCanIrqGate_t gate{};
        embrHalCanIrqGateInit(&gate);
        ASSERT_TRUE(embrHalCanIrqGateEnter(&gate));
        EXPECT_TRUE(embrHalCanIrqGateStopBegin(&gate));
        embrHalCanIrqGateExit(&gate);
        embrHalCanIrqGateStopWait(&gate);
        EXPECT_FALSE(embrHalCanIrqGateEnter(&gate));
    }
}

/* ==== Two-Thread ThreadSanitizer (host-tsan) Concurrency Tests ============ */

/**
 * Catches missing acquire/release memory ordering or data races in the SPSC RX
 * ring and lost-frame accounting under concurrent ISR producer and task
 * consumer threads (verified under ThreadSanitizer in `host-tsan`).
 */
TEST(
    HalCanTest,
    TwoThreadRxRingAndLostAccountingPassesTsan
)
{
    constexpr uint32_t kTotalFrames = 10000U;
    embrHalCanRxRing_t ring{};
    embrHalCanRxRingInit(&ring);
    std::atomic<bool> done{false};

    std::thread isrThread(
        [&]
        {
            for (uint32_t seq = 0U; seq < kTotalFrames; ++seq)
            {
                const embrHalCanFrame_t f = makeSeqFrame(seq);
                (void)embrHalCanRxRingPushIsr(&ring, &f);
            }
            done.store(true, std::memory_order_release);
        }
    );

    uint32_t          received = 0U;
    uint32_t          lost     = 0U;
    uint32_t          lastSeq  = 0U;
    bool              bHasLast = false;
    embrHalCanFrame_t out{};

    while (true)
    {
        if (embrHalCanRxRingPop(&ring, &out))
        {
            const uint32_t seq = readSeqFrame(out);
            EXPECT_EQ(out.data[4], static_cast<uint8_t>(~out.data[0]));
            if (bHasLast)
            {
                EXPECT_GT(seq, lastSeq);
            }
            lastSeq  = seq;
            bHasLast = true;
            received++;
        }
        else
        {
            lost += embrHalCanRxRingTakeLost(&ring);
            if (done.load(std::memory_order_acquire))
            {
                // Drain any final frames published before `done`.
                while (embrHalCanRxRingPop(&ring, &out))
                {
                    received++;
                }
                lost += embrHalCanRxRingTakeLost(&ring);
                break;
            }
        }
    }

    isrThread.join();
    EXPECT_EQ(received + lost, kTotalFrames);
}

/**
 * Catches cross-core callback-after-stop races: an ISR thread invokes the
 * callback while the task thread disables the fake IRQ and calls
 * `embrHalCanIrqGateStop()`. No callback invocation may observe or run after
 * `Stop()` returns (verified under ThreadSanitizer in `host-tsan`).
 */
TEST(
    HalCanTest,
    TwoThreadStopQuiescesCallbackPassesTsan
)
{
    for (int round = 0; round < 200; ++round)
    {
        embrHalCanIrqGate_t gate{};
        embrHalCanIrqGateInit(&gate);
        std::atomic<bool> irqEnabled{true};
        std::atomic<bool> afterStop{false};
        std::atomic<int>  cbAfterStop{0};

        std::thread isrThread(
            [&]
            {
                while (irqEnabled.load(std::memory_order_acquire))
                {
                    if (embrHalCanIrqGateEnter(&gate))
                    {
                        if (afterStop.load(std::memory_order_acquire))
                        {
                            cbAfterStop.fetch_add(1, std::memory_order_relaxed);
                        }
                        embrHalCanIrqGateExit(&gate);
                    }
                }
            }
        );

        std::this_thread::yield();
        irqEnabled.store(false, std::memory_order_release);
        embrHalCanIrqGateStop(&gate);
        afterStop.store(true, std::memory_order_release);

        isrThread.join();
        EXPECT_EQ(cbAfterStop.load(), 0) << "round=" << round;
    }
}
