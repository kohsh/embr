/**
 * @file SharedObjectTest.cpp
 * @brief Several threads on one HAL object, in an EMBR_HAL_THREAD_SAFE build.
 */

/* ==== Library Includes ==================================================== */
#include <embr/hal/spi.h>
#include <embr/hal/uart.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <latch>
#include <thread>
#include <vector>

static_assert(EMBR_HAL_THREAD_SAFE == 1);

namespace
{

using namespace std::chrono_literals;

/* ==== Internal Types ====================================================== */

/**
 * @brief A bus that notices two transfers at once. What it sent is a plain
 *        vector, so ThreadSanitizer sees any access the lock doesn't order.
 */
class Bus
{
  public:
    Bus()
    {
        static const embrHalSpiOps_t kOps = {
            .transmit    = &Bus::transmit,
            .transmitDma = &Bus::transmitDma,
            .transfer    = nullptr,
            .start       = nullptr,
            .cancel      = nullptr,
        };
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    embrHalSpiObj_t      obj{};
    std::vector<uint8_t> sent;
    std::atomic<int>     inside{0};
    std::atomic<int>     collisions{0};
    /** @brief Transfers wait here while it is set. */
    std::atomic<bool> bHold{false};

  private:
    bool send(
        const uint8_t *pData,
        uint16_t       len
    )
    {
        if (inside.fetch_add(1) != 0)
        {
            collisions.fetch_add(1);
        }
        while (bHold.load())
        {
            std::this_thread::yield();
        }
        for (uint16_t i = 0U; i < len; ++i)
        {
            sent.push_back(pData[i]);
        }
        inside.fetch_sub(1);
        return true;
    }

    static bool transmit(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        return static_cast<Bus *>(pCtx)->send(pData, len);
    }

    static bool transmitDma(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len
    )
    {
        return static_cast<Bus *>(pCtx)->send(pData, len);
    }
};

/* ==== Helpers ============================================================= */

/** @brief Waits until a transfer is on @p bus. */
void
waitInside
(
    const Bus &bus
)
{
    while (bus.inside.load() == 0)
    {
        std::this_thread::yield();
    }
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    OsHalSharedObjectTest,
    ASecondTransferWaitsForTheFirst
)
{
    Bus bus;
    bus.bHold = true;
    std::thread first(
        [&bus]
        {
            const std::array<uint8_t, 2> data{1U, 1U};
            EXPECT_TRUE(embrHalSpiTransmit(
                &bus.obj.iface, data.data(), 2U, EMBR_HAL_WAIT_FOREVER
            ));
        }
    );
    waitInside(bus);
    std::atomic<bool> bSecondDone{false};
    std::thread       second(
        [&bus, &bSecondDone]
        {
            const std::array<uint8_t, 2> data{2U, 2U};
            EXPECT_TRUE(embrHalSpiTransmit(
                &bus.obj.iface, data.data(), 2U, EMBR_HAL_WAIT_FOREVER
            ));
            bSecondDone = true;
        }
    );
    std::this_thread::sleep_for(50ms);
    EXPECT_FALSE(bSecondDone.load());
    EXPECT_EQ(bus.inside.load(), 1) << "the second got in";

    bus.bHold = false;
    first.join();
    second.join();
    EXPECT_EQ(bus.collisions.load(), 0);
    EXPECT_EQ(bus.sent, (std::vector<uint8_t>{1U, 1U, 2U, 2U}));
}

TEST(
    OsHalSharedObjectTest,
    WaitingEndsAtTheTimeout
)
{
    Bus bus;
    bus.bHold          = true;
    const uint8_t byte = 1U;
    std::thread   first(
        [&bus, &byte]
        {
            EXPECT_TRUE(embrHalSpiTransmit(
                &bus.obj.iface, &byte, 1U, EMBR_HAL_WAIT_FOREVER
            ));
        }
    );
    waitInside(bus);

    const auto start = std::chrono::steady_clock::now();
    EXPECT_FALSE(embrHalSpiTransmit(&bus.obj.iface, &byte, 1U, 30U));
    EXPECT_GE(std::chrono::steady_clock::now() - start, 30ms);
    EXPECT_FALSE(embrHalSpiTransmitDma(&bus.obj.iface, &byte, 1U))
        << "starting one doesn't wait";

    bus.bHold = false;
    first.join();
    EXPECT_TRUE(embrHalSpiTransmit(&bus.obj.iface, &byte, 1U, 0U))
        << "free again";
    EXPECT_EQ(bus.collisions.load(), 0);
}

TEST(
    OsHalSharedObjectTest,
    ManyThreadsNeverMixTheirTransfers
)
{
    constexpr int     kThreads   = 8;
    constexpr int     kTransfers = 500;
    constexpr uint8_t kLength    = 16U;

    Bus                      bus;
    std::latch               go(kThreads);
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int id = 0; id < kThreads; ++id)
    {
        threads.emplace_back(
            [&bus, &go, id]
            {
                std::array<uint8_t, kLength> data{};
                data.fill(static_cast<uint8_t>(id));
                go.arrive_and_wait();
                for (int i = 0; i < kTransfers; ++i)
                {
                    EXPECT_TRUE(embrHalSpiTransmit(
                        &bus.obj.iface, data.data(), kLength,
                        EMBR_HAL_WAIT_FOREVER
                    ));
                }
            }
        );
    }
    for (auto &thread : threads)
    {
        thread.join();
    }

    EXPECT_EQ(bus.collisions.load(), 0);
    ASSERT_EQ(bus.sent.size(), size_t{kThreads} * kTransfers * kLength);
    for (size_t i = 0U; i < bus.sent.size(); ++i)
    {
        ASSERT_EQ(bus.sent[i], bus.sent[i - (i % kLength)]) << "at " << i;
    }
}

TEST(
    OsHalSharedObjectTest,
    AnInterfaceWithoutALockStillWorks
)
{
    // A driver's test, or a product's own backend, may not have one.
    Bus bus;
    bus.obj.iface.pLock = nullptr;
    const uint8_t byte  = 7U;
    EXPECT_TRUE(embrHalSpiTransmit(&bus.obj.iface, &byte, 1U, 0U));
    EXPECT_EQ(bus.sent, std::vector<uint8_t>{7U});
}

TEST(
    OsHalSharedObjectTest,
    TheUartHoldsItsLockToo
)
{
    struct Line
    {
        embrHalUartObj_t obj{};
        bool             bLocked = false;
    } line;
    static const embrHalUartOps_t kOps = {
        .enableRxIrq = nullptr,
        .setTxIrq    = nullptr,
        .transmitBlocking =
            [](void *pCtx, const uint8_t *, uint16_t, uint32_t)
        {
            // Another thread can't have it now.
            auto *pLine = static_cast<Line *>(pCtx);
            std::thread(
                [pLine]
                { pLine->bLocked = !embrHalLockTake(&pLine->obj.lock, 0U); }
            ).join();
            return true;
        },
        .writeByteIsr   = nullptr,
        .startTransmit  = nullptr,
        .cancelTransmit = nullptr,
        .startReceive   = nullptr,
        .receive        = nullptr,
        .takeOverrun    = nullptr,
        .stopReceive    = nullptr,
    };
    line.obj.iface.pOps = &kOps;
    line.obj.iface.pCtx = &line;
    EMBR_HAL_LOCK_BIND(&line.obj);
    const uint8_t byte = 1U;
    EXPECT_TRUE(embrHalUartTransmit(&line.obj.iface, &byte, 1U, 100U));
    EXPECT_TRUE(line.bLocked);
    EXPECT_TRUE(embrHalLockTake(&line.obj.lock, 0U)) << "given back";
    embrHalLockGive(&line.obj.lock);
}
