/**
 * @file WaiterTest.cpp
 * @brief Unit and multi-threaded ThreadSanitizer tests for
 *        `embr/os_hal/waiter.h`: sleeping wait, timeout cancellation, and
 *        late-completion draining.
 */

/* ==== Application Includes ================================================ */
#include "tests/FakeChip.h"

extern "C"
{
#include "irq/spi_async.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/os_hal/waiter.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>

namespace
{

/* ==== Internal Types ====================================================== */

/** @brief An SPI on the engine that the chips run; its interrupt is a call or a thread. */
class AsyncSpi
{
  public:
    explicit AsyncSpi(
        embrOsHalWaiter_t *pWaiter
    )
    {
        static constexpr embrHalSpiAsyncPort_t kPort = {
            .pIrq     = &embr::hal::test::kTwoCores,
            .arm      = &AsyncSpi::arm,
            .takeDone = &AsyncSpi::takeDone,
            .stop     = &AsyncSpi::stop,
        };
        embrHalSpiConfig_t config{};
        config.doneCb   = &embrOsHalWaiterDone;
        config.pDoneCtx = pWaiter;
        embrHalSpiAsyncInit(&async, &kPort, this, &config);
        static const embrHalSpiOps_t kOps = {
            .transmit    = nullptr,
            .transmitDma = nullptr,
            .transfer    = nullptr,
            .start       = &AsyncSpi::start,
            .cancel      = &AsyncSpi::cancel,
        };
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    /** @brief The interrupt; does nothing if no transfer runs. */
    void completeFromIsr(
        embrHalStatus_t status
    )
    {
        nextStatus.store(status);
        embrHalSpiAsyncInterrupt(&async);
    }

    embrHalSpiObj_t              obj{};
    embrHalSpiAsync_t            async{};
    embrHalStatus_t              startReturn       = EMBR_HAL_OK;
    bool                         bCompleteInline   = false;
    bool                         bLateDoneInCancel = false;
    std::atomic<int>             startCalls{0};
    std::atomic<int>             cancelCalls{0};
    std::atomic<embrHalStatus_t> nextStatus{EMBR_HAL_OK};

  private:
    static bool arm(
        void                    *pCtx,
        const embrHalSpiChunk_t *pChunk
    )
    {
        auto *pSelf       = static_cast<AsyncSpi *>(pCtx);
        pSelf->m_armed    = *pChunk;
        pSelf->m_bRunning = true;
        return true;
    }

    static bool takeDone(
        void            *pCtx,
        embrHalStatus_t *pStatus
    )
    {
        auto *pSelf = static_cast<AsyncSpi *>(pCtx);
        if (!pSelf->m_bRunning)
        {
            return false;
        }
        pSelf->m_bRunning = false;
        for (uint32_t i = 0U; i < pSelf->m_armed.len; ++i)
        {
            pSelf->m_armed.pRx[i] = static_cast<uint8_t>(0xA0U + (i & 0x0FU));
        }
        *pStatus = pSelf->nextStatus.load();
        return true;
    }

    static void stop(
        void *pCtx
    )
    {
        static_cast<AsyncSpi *>(pCtx)->m_bRunning = false;
    }

    static embrHalStatus_t start(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len
    )
    {
        auto *pSelf = static_cast<AsyncSpi *>(pCtx);
        pSelf->startCalls.fetch_add(1);
        if (pSelf->startReturn != EMBR_HAL_OK)
        {
            return pSelf->startReturn;
        }
        const embrHalSpiChunk_t all = {.pTx = pTx, .pRx = pRx, .len = len};
        const embrHalStatus_t   status =
            embrHalSpiAsyncStart(&pSelf->async, &all, len, false);
        if (pSelf->bCompleteInline)
        {
            pSelf->completeFromIsr(EMBR_HAL_OK);
        }
        return status;
    }

    static void cancel(
        void *pCtx
    )
    {
        auto *pSelf = static_cast<AsyncSpi *>(pCtx);
        pSelf->cancelCalls.fetch_add(1);
        if (pSelf->bLateDoneInCancel)
        {
            // Right after the wait has timed out, and before the hardware is stopped.
            pSelf->bLateDoneInCancel = false;
            pSelf->completeFromIsr(EMBR_HAL_OK);
        }
        embrHalSpiAsyncCancel(&pSelf->async);
    }

    /** The hardware: only touched with the lock held. */
    bool              m_bRunning = false;
    embrHalSpiChunk_t m_armed{};
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    OsHalWaiterTest,
    InvalidArgumentsAndInitFailure
)
{
    embrOsHalWaiter_t waiter{};

    EXPECT_FALSE(embrOsHalWaiterInit(nullptr));
    EXPECT_EQ(embrOsHalWaiterWait(&waiter, 10U), EMBR_HAL_INVALID);

    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));
    EXPECT_EQ(embrOsHalWaiterWait(nullptr, 10U), EMBR_HAL_INVALID);

    uint8_t buf[4]{};
    EXPECT_EQ(
        embrOsHalSpiTransfer(&waiter, nullptr, buf, buf, 4U, 10U),
        EMBR_HAL_INVALID
    );
    const embrHalSpiObj_t empty{};
    EXPECT_EQ(
        embrOsHalSpiTransfer(&waiter, &empty.iface, buf, buf, 4U, 10U),
        EMBR_HAL_INVALID
    );

    AsyncSpi spi(&waiter);
    EXPECT_EQ(
        embrOsHalSpiTransfer(&waiter, &spi.obj.iface, buf, buf, 0U, 10U),
        EMBR_HAL_OK
    );
    EXPECT_EQ(spi.startCalls.load(), 0);

    spi.startReturn = EMBR_HAL_UNSUPPORTED;
    EXPECT_EQ(
        embrOsHalSpiTransfer(&waiter, &spi.obj.iface, buf, buf, 4U, 10U),
        EMBR_HAL_UNSUPPORTED
    );
}

TEST(
    OsHalWaiterTest,
    SynchronousCompletionAndStatusPropagation
)
{
    embrOsHalWaiter_t waiter{};
    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));

    // Direct WaiterDone -> WaiterWait propagates error status cleanly.
    embrOsHalWaiterDone(&waiter, EMBR_HAL_ERROR);
    EXPECT_EQ(embrOsHalWaiterWait(&waiter, 10U), EMBR_HAL_ERROR);

    // Inline completion during Start() returns OK without blocking.
    AsyncSpi spi(&waiter);
    spi.bCompleteInline = true;
    std::array<uint8_t, 4> tx{1U, 2U, 3U, 4U};
    std::array<uint8_t, 4> rx{};
    EXPECT_EQ(
        embrOsHalSpiTransfer(
            &waiter, &spi.obj.iface, tx.data(), rx.data(), 4U, 50U
        ),
        EMBR_HAL_OK
    );
    EXPECT_EQ(rx, (std::array<uint8_t, 4>{0xA0U, 0xA1U, 0xA2U, 0xA3U}));
}

TEST(
    OsHalWaiterTest,
    TimeoutCancelsTransferAndLateCompletionCannotWakeNextWait
)
{
    // Catches: a completion that fires in the window between semTake timing out
    // and embrHalSpiCancel() stopping the ISR leaving a stale semaphore token
    // that would immediately wake the next wait with stale status.
    embrOsHalWaiter_t waiter{};
    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));

    AsyncSpi               spi(&waiter);
    std::array<uint8_t, 4> tx{1U, 2U, 3U, 4U};
    std::array<uint8_t, 4> rx{};

    // Transfer 1: times out, and a late Done(OK) arrives right before cancel
    // stops the ISR.
    spi.bLateDoneInCancel = true;
    EXPECT_EQ(
        embrOsHalSpiTransfer(
            &waiter, &spi.obj.iface, tx.data(), rx.data(), 4U, 1U
        ),
        EMBR_HAL_TIMEOUT
    );
    EXPECT_EQ(spi.cancelCalls.load(), 1);

    // Transfer 2: never completes — must ALSO time out, NOT wake from transfer
    // 1's late Done(OK)!
    EXPECT_EQ(
        embrOsHalSpiTransfer(
            &waiter, &spi.obj.iface, tx.data(), rx.data(), 4U, 1U
        ),
        EMBR_HAL_TIMEOUT
    );
    EXPECT_EQ(spi.cancelCalls.load(), 2);
}

TEST(
    OsHalWaiterTest,
    TwoThreadCompletionAndTimeoutRacePassesTsan
)
{
    // Catches: data races between the sleeping task (start, semTake, cancel,
    // drain) and an ISR thread completing transfers with varying timing,
    // including completions racing with timeout cancellation.
    embrOsHalWaiter_t waiter{};
    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));

    AsyncSpi          spi(&waiter);
    std::atomic<bool> bStop{false};

    std::thread isrThread(
        [&]
        {
            int n = 0;
            while (!bStop.load(std::memory_order_acquire))
            {
                ++n;
                // Alternate between immediate completions and error statuses.
                const embrHalStatus_t st =
                    ((n % 5) == 0) ? EMBR_HAL_ERROR : EMBR_HAL_OK;
                spi.completeFromIsr(st);
            }
        }
    );

    std::array<uint8_t, 8> tx{1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
    std::array<uint8_t, 8> rx{};
    int                    okCount  = 0;
    int                    errCount = 0;
    for (int i = 0; i < 300; ++i)
    {
        // Mix normal waits with 0 ms timeouts to exercise the cancel + drain
        // race against the live ISR thread.
        const uint32_t        timeout = ((i % 7) == 0) ? 0U : 1000U;
        const embrHalStatus_t st      = embrOsHalSpiTransfer(
            &waiter, &spi.obj.iface, tx.data(), rx.data(), 8U, timeout
        );
        if (st == EMBR_HAL_OK)
        {
            ++okCount;
            EXPECT_EQ(rx[0], 0xA0U);
            EXPECT_EQ(rx[7], 0xA7U);
        }
        else if (st == EMBR_HAL_ERROR)
        {
            ++errCount;
        }
        else
        {
            EXPECT_EQ(st, EMBR_HAL_TIMEOUT);
        }
    }
    EXPECT_GT(okCount, 100);
    EXPECT_GT(errCount, 10);

    bStop.store(true, std::memory_order_release);
    isrThread.join();

    // After the thread stops, the semaphore must be empty (no stale token).
    EXPECT_EQ(embrOsHalWaiterWait(&waiter, 0U), EMBR_HAL_TIMEOUT);
}

/** I2C sleeps the same way: an answer, a refusal, and a device that never answers. */
TEST(
    OsHalWaiterTest,
    AnI2cTransferSleepsUntilItIsOver
)
{
    struct FakeI2c
    {
        embrOsHalWaiter_t *pWaiter;
        embrHalStatus_t    answer;
        bool               bAnswers;
        bool               bLate; /**< Answers just before it is cancelled. */
        int                cancels;
    };
    static const embrHalI2cOps_t kOps = {
        .transfer = nullptr,
        .start =
            [](void *pCtx, uint8_t, const uint8_t *, uint16_t, uint8_t *,
               uint16_t)
        {
            auto const *pI2c = static_cast<FakeI2c *>(pCtx);
            if (pI2c->bAnswers)
            {
                embrOsHalWaiterDone(pI2c->pWaiter, pI2c->answer);
            }
            return EMBR_HAL_OK;
        },
        .cancel =
            [](void *pCtx)
        {
            auto *pI2c = static_cast<FakeI2c *>(pCtx);
            pI2c->cancels++;
            if (pI2c->bLate)
            {
                embrOsHalWaiterDone(pI2c->pWaiter, EMBR_HAL_OK);
            }
        },
    };
    embrOsHalWaiter_t waiter{};
    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));
    FakeI2c fake{
        .pWaiter  = &waiter,
        .answer   = EMBR_HAL_OK,
        .bAnswers = true,
        .bLate    = false,
        .cancels  = 0,
    };
    embrHalI2cObj_t obj{};
    obj.iface.pOps = &kOps;
    obj.iface.pCtx = &fake;
    EMBR_HAL_LOCK_BIND(&obj);
    uint8_t    byte     = 0U;
    const auto transfer = [&](uint32_t timeoutMs)
    {
        return embrOsHalI2cTransfer(
            &waiter, &obj.iface, 0x76U, &byte, 1U, &byte, 1U, timeoutMs
        );
    };

    EXPECT_EQ(transfer(1000U), EMBR_HAL_OK);
    fake.answer = EMBR_HAL_NACK;
    EXPECT_EQ(transfer(1000U), EMBR_HAL_NACK);
    EXPECT_EQ(fake.cancels, 0);

    fake.bAnswers = false;
    fake.bLate    = true;
    EXPECT_EQ(transfer(1U), EMBR_HAL_TIMEOUT);
    EXPECT_EQ(fake.cancels, 1);
    fake.bLate = false;
    EXPECT_EQ(transfer(1U), EMBR_HAL_TIMEOUT) << "woken by the one before";
}

/** The ADC the same way, with its values. */
TEST(
    OsHalWaiterTest,
    AdcScansSleepUntilTheValuesAreThere
)
{
    struct FakeAdc
    {
        embrOsHalWaiter_t *pWaiter;
        bool               bAnswers;
        int                cancels;
    };
    static const embrHalAdcOps_t kOps = {
        .read = nullptr,
        .scan = nullptr,
        .start =
            [](void *pCtx, uint16_t *pValues, uint32_t scans)
        {
            const auto *pAdc = static_cast<FakeAdc *>(pCtx);
            if (pAdc->bAnswers)
            {
                std::fill_n(pValues, scans, uint16_t{7U});
                embrOsHalWaiterDone(pAdc->pWaiter, EMBR_HAL_OK);
            }
            return EMBR_HAL_OK;
        },
        .cancel =
            [](void *pCtx)
        {
            auto *pAdc = static_cast<FakeAdc *>(pCtx);
            pAdc->cancels++;
            embrOsHalWaiterDone(pAdc->pWaiter, EMBR_HAL_OK); // Too late
        },
        .toMillivolts = nullptr,
    };
    embrOsHalWaiter_t waiter{};
    ASSERT_TRUE(embrOsHalWaiterInit(&waiter));
    FakeAdc         fake{.pWaiter = &waiter, .bAnswers = true, .cancels = 0};
    embrHalAdcObj_t obj{};
    obj.iface.pOps     = &kOps;
    obj.iface.pCtx     = &fake;
    obj.iface.pinCount = 1U;
    std::array<uint16_t, 4> values{};
    const auto              scan = [&](uint32_t timeoutMs)
    {
        return embrOsHalAdcScans(
            &waiter, &obj.iface, values.data(), 4U, timeoutMs
        );
    };
    EXPECT_EQ(scan(1000U), EMBR_HAL_OK);
    EXPECT_EQ(values, (std::array<uint16_t, 4>{7U, 7U, 7U, 7U}));
    fake.bAnswers = false;
    EXPECT_EQ(scan(1U), EMBR_HAL_TIMEOUT);
    EXPECT_EQ(scan(1U), EMBR_HAL_TIMEOUT) << "woken by the one before";
    EXPECT_EQ(fake.cancels, 2);
}

namespace
{

/** @brief A UART whose bytes come from the test, from any thread. */
struct FakeUart
{
    FakeUart()
    {
        static const embrHalUartOps_t kOps = {
            .enableRxIrq      = nullptr,
            .setTxIrq         = nullptr,
            .transmitBlocking = nullptr,
            .writeByteIsr     = nullptr,
            .startTransmit =
                [](void *pCtx, const uint8_t *, uint16_t)
            {
                auto *pUart = static_cast<FakeUart *>(pCtx);
                if (pUart->bSends)
                {
                    embrOsHalUartSent(&pUart->waiter, EMBR_HAL_OK);
                }
                return EMBR_HAL_OK;
            },
            .cancelTransmit =
                [](void *pCtx)
            {
                auto *pUart = static_cast<FakeUart *>(pCtx);
                pUart->cancels++;
                embrOsHalUartSent(&pUart->waiter, EMBR_HAL_OK); // Too late
            },
            .startReceive = nullptr,
            .receive =
                [](void *pCtx, uint8_t *pOut, uint16_t max)
            {
                auto                  *pUart = static_cast<FakeUart *>(pCtx);
                const std::scoped_lock lock(pUart->mutex);
                uint16_t               len = 0U;
                for (; len < max && !pUart->bytes.empty(); ++len)
                {
                    pOut[len] = pUart->bytes.front();
                    pUart->bytes.pop_front();
                }
                return len;
            },
            .takeOverrun = nullptr,
            .stopReceive = nullptr,
        };
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
        bReady = embrOsHalUartWaiterInit(&waiter);
    }

    void come(
        uint8_t byte
    )
    {
        const std::scoped_lock lock(mutex);
        bytes.push_back(byte);
    }

    embrHalUartObj_t      obj{};
    embrOsHalUartWaiter_t waiter{};
    std::mutex            mutex;
    std::deque<uint8_t>   bytes;
    bool                  bReady  = false;
    bool                  bSends  = true;
    int                   cancels = 0;
};

} // namespace

TEST(
    OsHalWaiterTest,
    AUartSendsWhileTheTaskSleeps
)
{
    FakeUart uart;
    ASSERT_TRUE(uart.bReady);
    const uint8_t byte = 1U;
    const auto    send = [&](uint32_t timeoutMs)
    {
        return embrOsHalUartTransmit(
            &uart.waiter, &uart.obj.iface, &byte, 1U, timeoutMs
        );
    };
    EXPECT_EQ(send(1000U), EMBR_HAL_OK);
    uart.bSends = false;
    EXPECT_EQ(send(1U), EMBR_HAL_TIMEOUT);
    EXPECT_EQ(send(1U), EMBR_HAL_TIMEOUT) << "woken by the one before";
    EXPECT_EQ(uart.cancels, 2);
}

TEST(
    OsHalWaiterTest,
    AUartReceivesWhatIsThereAndWaitsForTheRest
)
{
    FakeUart               uart;
    std::array<uint8_t, 8> some{};
    const auto             take = [&](uint32_t timeoutMs)
    {
        return embrOsHalUartReceive(
            &uart.waiter, &uart.obj.iface, some.data(),
            static_cast<uint16_t>(some.size()), timeoutMs
        );
    };
    uart.come(1U);
    uart.come(2U);
    EXPECT_EQ(take(0U), 2U) << "there already: no signal is needed";
    EXPECT_EQ(take(1U), 0U);

    // The signal for bytes that were taken before: not a reason to come back empty.
    embrOsHalUartReady(&uart.waiter);
    std::thread wire(
        [&]
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            uart.come(3U);
            embrOsHalUartReady(&uart.waiter);
        }
    );
    EXPECT_EQ(take(10000U), 1U);
    EXPECT_EQ(some[0], 3U);
    wire.join();
}

/** For lost wake-ups: a sleeper that isn't woken takes ten seconds. */
TEST(
    OsHalWaiterTest,
    EveryByteWakesTheReceiver
)
{
    FakeUart      uart;
    constexpr int kBytes = 20000;
    std::thread   wire(
        [&]
        {
            for (int i = 0; i < kBytes; ++i)
            {
                uart.come(static_cast<uint8_t>(i));
                embrOsHalUartReady(&uart.waiter);
            }
        }
    );
    const auto start = std::chrono::steady_clock::now();
    int        got   = 0;
    while (got < kBytes)
    {
        std::array<uint8_t, 16> some{};
        const uint16_t          len = embrOsHalUartReceive(
            &uart.waiter, &uart.obj.iface, some.data(),
            static_cast<uint16_t>(some.size()), 10000U
        );
        ASSERT_GT(len, 0U);
        for (uint16_t i = 0U; i < len; ++i)
        {
            ASSERT_EQ(some.at(i), static_cast<uint8_t>(got + i));
        }
        got += len;
    }
    wire.join();
    EXPECT_LT(
        std::chrono::steady_clock::now() - start, std::chrono::seconds(10)
    );
}
