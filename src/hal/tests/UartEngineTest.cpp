/**
 * @file UartEngineTest.cpp
 * @brief Sending from memory and receiving into a ring (`irq/uart_engine.c`), with a DMA
 *        that writes to the ring by itself, and with a FIFO. How a transfer ends or is
 *        cancelled is `irq/async_op.c`: SpiTest.cpp has its races.
 */

/* ==== Application Includes ================================================ */
#include "FakeChip.h"

extern "C"
{
#include "irq/uart_engine.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/uart.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using embr::hal::test::kOneCore;
using embr::hal::test::kTwoCores;
using embr::hal::test::OtherCore;

/* ==== A UART ============================================================== */

/** @brief A UART whose bytes come and go when the test says so. */
struct FakeUart
{
    embrHalUartEngine_t engine{}; // First: the engine's context is this struct
    embrHalUartObj_t    obj{};
    bool                bDma;

    // The DMA
    uint8_t *pRing    = nullptr;
    uint32_t size     = 0U;
    uint32_t at       = 0U;
    uint32_t reported = 0U;
    // The FIFO
    std::deque<uint8_t> fifo;
    bool                bLost = false;
    // Sending
    const uint8_t *pTx   = nullptr;
    uint16_t       txLen = 0U;
    /** When the engine looks: bytes that a DMA stores right after. */
    std::vector<uint8_t> meanwhile;

    explicit FakeUart(
        bool                       bWithDma,
        const embrHalUartConfig_t &config = {},
        const embrHalIrqPort_t    &irq    = kOneCore
    )
    : bDma(bWithDma), m_port(portOn(irq))
    {
        embrHalUartEngineInit(&engine, &m_port, &config);
        static constexpr embrHalUartOps_t kOps = {
            .enableRxIrq      = nullptr,
            .setTxIrq         = nullptr,
            .transmitBlocking = nullptr,
            .writeByteIsr     = nullptr,
            .startTransmit    = &embrHalUartEngineStartTransmit,
            .cancelTransmit   = &embrHalUartEngineCancelTransmit,
            .startReceive     = &embrHalUartEngineStartReceive,
            .receive          = &embrHalUartEngineReceive,
            .takeOverrun      = &embrHalUartEngineTakeOverrun,
            .stopReceive      = &embrHalUartEngineStopReceive,
        };
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    /** @brief A byte comes in, without an interrupt. */
    void wire(
        uint8_t byte
    )
    {
        if (bDma)
        {
            pRing[at] = byte;
            at        = (at + 1U) % size;
        }
        else
        {
            fifo.push_back(byte);
        }
    }

    /** @brief @p count bytes, numbered on, with the interrupts a chip has for them. */
    void burst(
        uint32_t count
    )
    {
        for (uint32_t i = 0U; i < count; ++i)
        {
            wire(next++);
            if (bDma ? (at == 0U || at == size / 2U) : fifo.size() >= 4U)
            {
                embrHalUartEngineRxInterrupt(&engine, false);
            }
        }
    }

    /** @brief The line goes quiet. A FIFO tells only if a byte waits in it. */
    void pause()
    {
        if (bDma || !fifo.empty())
        {
            embrHalUartEngineRxInterrupt(&engine, true);
        }
    }

    embrHalStatus_t receive(
        std::vector<uint8_t> &ring
    )
    {
        return embrHalUartStartReceive(
            &obj.iface, ring.data(), static_cast<uint16_t>(ring.size())
        );
    }

    std::vector<uint8_t> take(
        uint16_t max
    )
    {
        std::vector<uint8_t> out(max);
        out.resize(embrHalUartReceive(&obj.iface, out.data(), max));
        return out;
    }

    uint8_t next = 0U;

  private:
    static FakeUart &self(
        void *pHw
    )
    {
        return *static_cast<FakeUart *>(pHw);
    }

    /** @brief What the engine calls, on @p irq. */
    static embrHalUartPort_t portOn(
        const embrHalIrqPort_t &irq
    )
    {
        return {
            .pIrq = &irq,
            .txStart =
                [](void *pHw, const uint8_t *pData, uint16_t len)
            {
                self(pHw).pTx   = pData;
                self(pHw).txLen = len;
                return true;
            },
            .txIsOver =
                [](void *pHw, embrHalStatus_t *pStatus)
            {
                *pStatus = EMBR_HAL_OK;
                return std::exchange(self(pHw).pTx, nullptr) != nullptr;
            },
            .txStop = [](void *pHw) { self(pHw).pTx = nullptr; },
            .rxStart =
                [](void *pHw, uint8_t *pRing, uint16_t ringBytes)
            {
                FakeUart &uart = self(pHw);
                uart.pRing     = pRing;
                uart.size      = ringBytes;
                uart.at        = 0U;
                uart.reported  = 0U;
                uart.fifo.clear();
                return true;
            },
            .rxTake =
                [](void *pHw, bool bAll, bool *pbLost)
            {
                FakeUart &uart = self(pHw);
                *pbLost        = std::exchange(uart.bLost, false);
                if (!uart.bDma)
                {
                    while (uart.fifo.size() > (bAll ? 0U : 1U))
                    {
                        embrHalUartEngineStore(&uart.engine, uart.fifo.front());
                        uart.fifo.pop_front();
                    }
                    return uint32_t{0U};
                }
                const uint32_t come =
                    ((uart.at + uart.size) - uart.reported) % uart.size;
                uart.reported = uart.at;
                // The DMA doesn't wait while the program copies.
                for (const uint8_t byte : std::exchange(uart.meanwhile, {}))
                {
                    uart.wire(byte);
                }
                return come;
            },
            .rxStop = [](void *) {},
        };
    }

    embrHalUartPort_t m_port;
};

/** @brief @p count numbers from @p first on, as FakeUart::burst() sends them. */
std::vector<uint8_t>
numbers
(
    uint32_t first,
    uint32_t count
)
{
    std::vector<uint8_t> out(count);
    for (uint32_t i = 0U; i < count; ++i)
    {
        out[i] = static_cast<uint8_t>(first + i);
    }
    return out;
}

} // namespace

/* ==== Tests: Receiving ==================================================== */

/** For bugs in the ring's arithmetic: each size, from each place, across the end. */
TEST(
    HalUartEngineTest,
    EveryByteComesOnceAndInOrder
)
{
    for (const bool bDma : {false, true})
    {
        for (uint32_t size = 2U; size <= 17U; ++size)
        {
            for (uint32_t step = 1U; step < size; ++step)
            {
                SCOPED_TRACE(
                    ::testing::Message() << bDma << ' ' << size << ' ' << step
                );
                std::vector<uint8_t> ring(size);
                FakeUart             uart(bDma);
                ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
                uint32_t sent = 0U;
                for (uint32_t i = 0U; i < 3U * size; ++i)
                {
                    uart.burst(step);
                    ASSERT_EQ(uart.take(40U), numbers(sent, step));
                    sent += step;
                }
                EXPECT_FALSE(embrHalUartTakeOverrun(&uart.obj.iface));
                EXPECT_TRUE(uart.take(40U).empty());
            }
        }
    }
}

TEST(
    HalUartEngineTest,
    ItGivesNoMoreThanAskedFor
)
{
    std::vector<uint8_t> ring(100U);
    FakeUart             uart(true);
    ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
    uart.burst(90U);
    EXPECT_EQ(uart.take(7U), numbers(0U, 7U));
    EXPECT_EQ(uart.take(70U), numbers(7U, 70U))
        << "more than is copied in one go";
    EXPECT_EQ(uart.take(70U), numbers(77U, 13U));
}

TEST(
    HalUartEngineTest,
    AnOverrunIsReportedOnceAndKeepsTheNewest
)
{
    for (const bool bDma : {false, true})
    {
        SCOPED_TRACE(bDma);
        std::vector<uint8_t> ring(8U);
        FakeUart             uart(bDma);
        ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
        uart.burst(8U);
        EXPECT_FALSE(embrHalUartTakeOverrun(&uart.obj.iface)) << "just full";
        uart.burst(3U);
        EXPECT_EQ(uart.take(40U), numbers(3U, 8U));
        EXPECT_TRUE(embrHalUartTakeOverrun(&uart.obj.iface));
        EXPECT_FALSE(embrHalUartTakeOverrun(&uart.obj.iface));
        uart.burst(2U);
        EXPECT_EQ(uart.take(40U), numbers(11U, 2U));

        uart.bLost = true; // By the hardware, before the ring
        uart.burst(1U);
        EXPECT_EQ(uart.take(40U), numbers(13U, 1U));
        EXPECT_TRUE(embrHalUartTakeOverrun(&uart.obj.iface));
    }
}

/** For the bug where bytes that the DMA overwrites during the copy are given out. */
TEST(
    HalUartEngineTest,
    BytesOverwrittenWhileTheyAreCopiedDontCount
)
{
    std::vector<uint8_t> ring(8U);
    FakeUart             uart(true);
    ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
    uart.burst(8U);
    uart.meanwhile = {8U, 9U, 10U};
    EXPECT_EQ(uart.take(40U), numbers(3U, 8U));
    EXPECT_TRUE(embrHalUartTakeOverrun(&uart.obj.iface));

    // Not over the oldest: nothing is lost.
    uart.next = 11U;
    uart.burst(4U);
    uart.meanwhile = {15U, 16U};
    EXPECT_EQ(uart.take(40U), numbers(11U, 6U));
    EXPECT_FALSE(embrHalUartTakeOverrun(&uart.obj.iface));
}

TEST(
    HalUartEngineTest,
    ItCallsBackAfterAPauseAndWhenHalfFull
)
{
    int                 calls = 0;
    embrHalUartConfig_t config{};
    config.pCbCtx    = &calls;
    config.rxReadyCb = [](void *pCtx)
    {
        ++*static_cast<int *>(pCtx);
    };
    std::vector<uint8_t> ring(16U);
    FakeUart             uart(true, config);
    ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
    embrHalUartEngineRxInterrupt(&uart.engine, true);
    EXPECT_EQ(calls, 0) << "nothing has come";
    uart.burst(7U);
    EXPECT_EQ(calls, 0);
    embrHalUartEngineRxInterrupt(&uart.engine, true);
    EXPECT_EQ(calls, 1) << "a pause";
    uart.burst(1U);
    EXPECT_EQ(calls, 2) << "half full";

    embrHalUartStopReceive(&uart.obj.iface);
    embrHalUartEngineRxInterrupt(&uart.engine, true);
    EXPECT_EQ(calls, 2) << "after it was stopped";
    EXPECT_TRUE(uart.take(40U).empty()) << "the ring is the caller's again";
    EXPECT_FALSE(embrHalUartEngineIsReceiving(&uart.engine));
    EXPECT_EQ(uart.receive(ring), EMBR_HAL_OK);
    EXPECT_EQ(uart.receive(ring), EMBR_HAL_BUSY);
}

/** For the bug where a late interrupt writes to a ring that isn't the UART's any more. */
TEST(
    HalUartEngineTest,
    NothingIsReceivedBeforeAStartOrAfterAStop
)
{
    std::vector<uint8_t> ring(8U);
    FakeUart             uart(false);
    uart.fifo.push_back(1U);
    embrHalUartEngineRxInterrupt(&uart.engine, true);
    EXPECT_TRUE(uart.take(8U).empty()) << "before the first start";

    ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
    uart.burst(3U);
    embrHalUartStopReceive(&uart.obj.iface);
    std::ranges::fill(ring, uint8_t{0xEEU});
    uart.wire(1U);
    embrHalUartEngineRxInterrupt(&uart.engine, true);
    EXPECT_TRUE(uart.take(8U).empty());
    EXPECT_EQ(ring, std::vector<uint8_t>(8U, 0xEEU));
}

/** For the bug where a burst that ends with an interrupt of its FIFO isn't told. */
TEST(
    HalUartEngineTest,
    EveryBurstIsToldWhateverItsLength
)
{
    for (const bool bDma : {false, true})
    {
        int                 calls = 0;
        embrHalUartConfig_t config{};
        config.pCbCtx    = &calls;
        config.rxReadyCb = [](void *pCtx)
        {
            ++*static_cast<int *>(pCtx);
        };
        std::vector<uint8_t> ring(64U);
        FakeUart             uart(bDma, config);
        ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
        uint32_t sent = 0U;
        for (uint32_t length = 1U; length < 30U; ++length)
        {
            SCOPED_TRACE(::testing::Message() << bDma << ' ' << length);
            calls = 0;
            uart.burst(length);
            uart.pause();
            EXPECT_GE(calls, 1);
            EXPECT_EQ(uart.take(64U), numbers(sent, length));
            sent += length;
        }
    }
}

/** Bytes from another core's interrupts, while this one takes them. */
TEST(
    HalUartTwoCoresTest,
    NothingIsLostBetweenTheCores
)
{
    std::atomic<int>    calls{0};
    embrHalUartConfig_t config{};
    config.pCbCtx    = &calls;
    config.rxReadyCb = [](void *pCtx)
    {
        static_cast<std::atomic<int> *>(pCtx)->fetch_add(1);
    };
    FakeUart              uart(false, config, kTwoCores);
    std::vector<uint8_t>  ring(64U);
    std::atomic<uint32_t> room{0U}; // What may be sent without an overrun
    ASSERT_EQ(uart.receive(ring), EMBR_HAL_OK);
    std::vector<uint8_t> got;
    {
        uint8_t         byte = 0U;
        const OtherCore other(
            [&]
            {
                if (room.load() != 0U)
                {
                    room.fetch_sub(1U);
                    const uint32_t state = kTwoCores.lock();
                    uart.wire(
                        byte++
                    ); // The wire asks nobody, but fifo is a deque
                    kTwoCores.unlock(state);
                    embrHalUartEngineRxInterrupt(&uart.engine, true);
                }
            }
        );
        room = 60U;
        while (got.size() < 20000U)
        {
            const std::vector<uint8_t> some = uart.take(50U);
            got.insert(got.end(), some.begin(), some.end());
            room.fetch_add(static_cast<uint32_t>(some.size()));
        }
        embrHalUartStopReceive(&uart.obj.iface);
        const int after = calls.load();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        EXPECT_EQ(calls.load(), after) << "called after it was stopped";
    }
    EXPECT_EQ(got, numbers(0U, static_cast<uint32_t>(got.size())));
    EXPECT_FALSE(embrHalUartTakeOverrun(&uart.obj.iface));
}

/* ==== Tests: Sending ====================================================== */

TEST(
    HalUartEngineTest,
    SendingEndsWithTheCallback
)
{
    int                 calls = 0;
    embrHalUartConfig_t config{};
    config.pCbCtx   = &calls;
    config.txDoneCb = [](void *pCtx, embrHalStatus_t status)
    {
        *static_cast<int *>(pCtx) += status == EMBR_HAL_OK ? 1 : 100;
    };
    FakeUart                   uart(true, config);
    const std::vector<uint8_t> data = numbers(0U, 10U);
    ASSERT_EQ(
        embrHalUartStartTransmit(&uart.obj.iface, data.data(), 10U), EMBR_HAL_OK
    );
    EXPECT_EQ(uart.pTx, data.data());
    EXPECT_EQ(uart.txLen, 10U);
    EXPECT_EQ(
        embrHalUartStartTransmit(&uart.obj.iface, data.data(), 10U),
        EMBR_HAL_BUSY
    );
    EXPECT_FALSE(embrHalUartEngineBeginTransmit(&uart.engine))
        << "a blocking call in between";
    embrHalUartEngineTxInterrupt(&uart.engine);
    EXPECT_EQ(calls, 1);

    ASSERT_EQ(
        embrHalUartStartTransmit(&uart.obj.iface, data.data(), 10U), EMBR_HAL_OK
    );
    embrHalUartCancelTransmit(&uart.obj.iface);
    EXPECT_EQ(uart.pTx, nullptr);
    embrHalUartEngineTxInterrupt(&uart.engine);
    EXPECT_EQ(calls, 1);
}
