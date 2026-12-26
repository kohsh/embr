/**
 * @file AsyncGateTest.cpp
 * @brief Who may use a peripheral (`irq/async_gate.h`), used as the backends use it: with
 *        the interrupt at every place it can come, and on another core.
 */

/* ==== Application Includes ================================================ */
#include "FakeChip.h"

extern "C"
{
#include "../irq/async_gate.h"
}

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace
{

using embr::hal::test::kOneCore;
using embr::hal::test::kTwoCores;
using embr::hal::test::OneCore;
using embr::hal::test::t_core;

/** @brief A backend as short as can be: its hardware is one flag. */
struct Device
{
    const embrHalIrqPort_t &irq;
    bool                    bLoop = false;
    embrHalAsyncGate_t      gate{};
    bool                    bHwRuns = false;
    std::function<void()>   onDone;

    bool start()
    {
        const uint32_t state = irq.lock();
        const bool     bOk   = embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_RUNNING);
        bHwRuns              = bHwRuns || bOk;
        irq.unlock(state);
        return bOk;
    }

    void interrupt()
    {
        uint32_t state = irq.lock();
        bool     bCall = false;
        if (bHwRuns)
        {
            bCall = bLoop ? embrHalAsyncPass(&gate) : embrHalAsyncFinish(&gate);
            bHwRuns = bLoop;
        }
        irq.unlock(state);
        if (bCall)
        {
            onDone();
            state = irq.lock();
            embrHalAsyncCalledBack(&gate);
            irq.unlock(state);
        }
    }

    void cancel()
    {
        uint32_t state = irq.lock();
        if (embrHalAsyncCancelBegin(&gate))
        {
            bHwRuns = false;
            while (embrHalAsyncIsCallingBack(&gate))
            {
                irq.unlock(state);
                state = irq.lock();
            }
            embrHalAsyncCancelEnd(&gate);
        }
        irq.unlock(state);
    }
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    HalAsyncGateTest,
    OneUserAtATime
)
{
    embrHalAsyncGate_t gate{};
    ASSERT_TRUE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_BLOCKING));
    EXPECT_FALSE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_RUNNING));
    EXPECT_FALSE(embrHalAsyncFinish(&gate))
        << "an interrupt that isn't its own";
    EXPECT_FALSE(embrHalAsyncCancelBegin(&gate)) << "a task polls it";
    embrHalAsyncEnd(&gate);

    ASSERT_TRUE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_RUNNING));
    EXPECT_FALSE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_BLOCKING));
    EXPECT_TRUE(embrHalAsyncPass(&gate));
    EXPECT_EQ(gate.mode, EMBR_HAL_ASYNC_RUNNING) << "it goes on";
    embrHalAsyncCalledBack(&gate);
    EXPECT_TRUE(embrHalAsyncFinish(&gate));
    EXPECT_FALSE(embrHalAsyncFinish(&gate)) << "finished twice";
    EXPECT_TRUE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_RUNNING))
        << "the callback starts the next one";
    ASSERT_TRUE(embrHalAsyncCancelBegin(&gate));
    EXPECT_FALSE(embrHalAsyncCancelBegin(&gate)) << "cancelled twice";
    EXPECT_FALSE(embrHalAsyncBegin(&gate, EMBR_HAL_ASYNC_RUNNING));
    EXPECT_TRUE(embrHalAsyncIsCallingBack(&gate));
    embrHalAsyncCalledBack(&gate);
    EXPECT_FALSE(embrHalAsyncIsCallingBack(&gate));
    embrHalAsyncCancelEnd(&gate);
    EXPECT_EQ(gate.mode, EMBR_HAL_ASYNC_IDLE);
}

TEST(
    HalAsyncGateTest,
    CancelledIsOverWhereverTheInterruptComes
)
{
    for (const bool bLoop : {false, true})
    {
        const int places = OneCore::everywhere(
            [&](int at)
            {
                SCOPED_TRACE(at);
                int    calls = 0;
                Device device{.irq     = kOneCore,
                              .bLoop   = bLoop,
                              .gate    = {},
                              .bHwRuns = false,
                              .onDone  = {}};
                device.onDone = [&]
                {
                    ++calls;
                };
                OneCore::get().interrupt = [&]
                {
                    device.interrupt();
                };
                ASSERT_TRUE(device.start());
                device.cancel();
                const int before        = calls;
                OneCore::get().injectAt = -1;
                device.interrupt();
                EXPECT_EQ(calls, before) << "after the cancel";
                EXPECT_TRUE(device.start()) << "still taken";
            }
        );
        EXPECT_GE(places, 4);
    }
}

/** For the bug where cancel returns while the callback runs on the other core. */
TEST(
    HalAsyncGateTest,
    CancelWaitsForTheOtherCore
)
{
    for (const bool bLoop : {false, true})
    {
        int              value = 0; // Plain: ThreadSanitizer sees unordered use
        bool             bAlive = false;
        int              bad    = 0;
        std::atomic<int> calls{0};
        Device           device{.irq     = kTwoCores,
                                .bLoop   = bLoop,
                                .gate    = {},
                                .bHwRuns = false,
                                .onDone  = {}};
        device.onDone = [&]
        {
            bad += bAlive ? 0 : 1;
            value++;
            calls.fetch_add(1);
            if (!bLoop)
            {
                (void)device.start(); // Refused once it is being cancelled
            }
        };
        std::atomic<bool> bStop{false};
        std::thread       other(
            [&]
            {
                t_core = 1U;
                while (!bStop.load())
                {
                    device.interrupt();
                }
            }
        );
        for (int round = 0; round < 3000; ++round)
        {
            bAlive = true;
            ASSERT_TRUE(device.start());
            for (int i = 0; i < round % 8; ++i)
            {
                std::this_thread::yield();
            }
            device.cancel();
            bAlive = false;
            value  = 0;
        }
        bStop = true;
        other.join();
        EXPECT_EQ(bad, 0);
        EXPECT_GT(calls.load(), 100)
            << "hardly ever called: this proves nothing";
    }
}
