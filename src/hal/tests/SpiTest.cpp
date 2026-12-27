/**
 * @file SpiTest.cpp
 * @brief `embr/hal/spi.h` on the engine that the chips run (`irq/spi_async.c`), with
 *        the interrupt at every place it can come, and with a second core.
 */

/* ==== Application Includes ================================================ */
#include "FakeChip.h"

extern "C"
{
#include "irq/spi_async.h"
}

/* ==== Library Includes ==================================================== */
#include <embr/hal/spi.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

namespace
{

using embr::hal::test::FakeInterrupt;
using embr::hal::test::kOneCore;
using embr::hal::test::kTwoCores;
using embr::hal::test::letOtherCoreRun;
using embr::hal::test::OneCore;
using embr::hal::test::OtherCore;

/* ==== Internal Types ====================================================== */

/** @brief An SPI whose DMA runs when the test says so. */
class FakeSpiBackend
{
  public:
    static constexpr uint32_t kDefaultMaxChunk = 65535U;

    explicit FakeSpiBackend(
        bool                         bDma     = true,
        uint32_t                     maxChunk = kDefaultMaxChunk,
        const embrHalSpiAsyncPort_t &port     = kPort
    )
    : bHasDma(bDma), maxChunkBytes(maxChunk)
    {
        const embrHalSpiConfig_t config{};
        embrHalSpiAsyncInit(&async, &port, this, &config);
        static const embrHalSpiOps_t kOps = {
            .transmit    = &FakeSpiBackend::transmit,
            .transmitDma = &FakeSpiBackend::transmitDma,
            .transfer    = &FakeSpiBackend::transfer,
            .start       = &FakeSpiBackend::start,
            .cancel      = &FakeSpiBackend::cancel,
        };
        obj.iface.pOps = &kOps;
        obj.iface.pCtx = this;
        EMBR_HAL_LOCK_BIND(&obj);
    }

    /** @brief The DMA gets to the end of its chunk, and the interrupt comes. */
    void fireChunkIsr(
        embrHalStatus_t status = EMBR_HAL_OK
    )
    {
        chunkStatus = status;
        embrHalSpiAsyncInterrupt(&async);
    }

    /** @brief The DMA of the fake, for a chip with the lock @p irq. */
    static constexpr embrHalSpiAsyncPort_t portOn(
        const embrHalIrqPort_t &irq
    )
    {
        return {
            .pIrq     = &irq,
            .arm      = &FakeSpiBackend::arm,
            .takeDone = &FakeSpiBackend::takeDone,
            .stop     = &FakeSpiBackend::stop,
        };
    }

    static const embrHalSpiAsyncPort_t kPort;
    static const embrHalSpiAsyncPort_t kTwoCorePort;

    embrHalSpiObj_t      obj{};
    embrHalSpiAsync_t    async{};
    bool                 bHasDma       = true;
    uint32_t             maxChunkBytes = kDefaultMaxChunk;
    uint8_t              echoXor       = 0x00U;
    std::vector<uint8_t> wireTx;
    /** Plain, as the hardware's registers: only touched with the lock held. */
    bool              bHwRunning  = false;
    bool              bRefuse     = false; /**< The DMA doesn't start. */
    embrHalStatus_t   chunkStatus = EMBR_HAL_OK;
    embrHalSpiChunk_t armedChunk{};
    int               chunksArmed = 0;

  private:
    void executeWire(
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len
    )
    {
        for (uint32_t i = 0U; i < len; ++i)
        {
            const uint8_t txByte = (pTx != nullptr) ? pTx[i] : 0xFFU;
            wireTx.push_back(txByte);
            const auto rxByte = static_cast<uint8_t>(txByte ^ echoXor);
            if (pRx != nullptr)
            {
                pRx[i] = rxByte;
            }
        }
    }

    static FakeSpiBackend &self(
        void *pCtx
    )
    {
        return *static_cast<FakeSpiBackend *>(pCtx);
    }

    static bool arm(
        void                    *pCtx,
        const embrHalSpiChunk_t *pChunk
    )
    {
        FakeSpiBackend &spi = self(pCtx);
        EXPECT_FALSE(spi.bHwRunning) << "started while it runs";
        if (spi.bRefuse)
        {
            return false;
        }
        spi.chunksArmed++;
        spi.armedChunk = *pChunk;
        spi.bHwRunning = true;
        return true;
    }

    static bool takeDone(
        void            *pCtx,
        embrHalStatus_t *pStatus
    )
    {
        FakeSpiBackend &spi = self(pCtx);
        if (!spi.bHwRunning)
        {
            return false;
        }
        spi.bHwRunning = false;
        if (spi.chunkStatus == EMBR_HAL_OK)
        {
            spi.executeWire(
                spi.armedChunk.pTx, spi.armedChunk.pRx, spi.armedChunk.len
            );
        }
        *pStatus = spi.chunkStatus;
        return true;
    }

    static void stop(
        void *pCtx
    )
    {
        self(pCtx).bHwRunning = false;
    }

    static bool transmit(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len,
        uint32_t       timeoutMs
    )
    {
        return transfer(pCtx, pData, nullptr, len, timeoutMs) == EMBR_HAL_OK;
    }

    static bool transmitDma(
        void          *pCtx,
        const uint8_t *pData,
        uint16_t       len
    )
    {
        FakeSpiBackend         &spi = self(pCtx);
        const embrHalSpiChunk_t all = {
            .pTx = pData,
            .pRx = nullptr,
            .len = len,
        };
        return spi.bHasDma && embrHalSpiAsyncStart(
                                  &spi.async, &all, spi.maxChunkBytes, true
                              ) == EMBR_HAL_OK;
    }

    static embrHalStatus_t transfer(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len,
        uint32_t /*timeoutMs*/
    )
    {
        FakeSpiBackend &spi = self(pCtx);
        if (!embrHalSpiAsyncBeginBlocking(&spi.async))
        {
            return EMBR_HAL_BUSY;
        }
        spi.executeWire(pTx, pRx, len);
        embrHalSpiAsyncEndBlocking(&spi.async);
        return EMBR_HAL_OK;
    }

    static embrHalStatus_t start(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len
    )
    {
        FakeSpiBackend &spi = self(pCtx);
        if (!spi.bHasDma)
        {
            return EMBR_HAL_UNSUPPORTED;
        }
        const embrHalSpiChunk_t all = {.pTx = pTx, .pRx = pRx, .len = len};
        return embrHalSpiAsyncStart(&spi.async, &all, spi.maxChunkBytes, false);
    }

    static void cancel(
        void *pCtx
    )
    {
        embrHalSpiAsyncCancel(&self(pCtx).async);
    }
};

constexpr embrHalSpiAsyncPort_t FakeSpiBackend::kPort = portOn(kOneCore);
constexpr embrHalSpiAsyncPort_t FakeSpiBackend::kTwoCorePort =
    portOn(kTwoCores);

/** @brief What a finished transfer leaves behind. */
struct Done
{
    int             calls = 0;
    embrHalStatus_t last  = EMBR_HAL_INVALID;

    static void on(
        void           *pCtx,
        embrHalStatus_t status
    )
    {
        auto *pDone = static_cast<Done *>(pCtx);
        pDone->calls++;
        pDone->last = status;
    }
};

} // namespace

/* ==== Contract Tests ====================================================== */

TEST(
    HalSpiTest,
    InvalidArgumentsAreRejected
)
{
    const embrHalSpiObj_t empty{};
    uint8_t               buf[4]{};

    EXPECT_EQ(embrHalSpiTransfer(nullptr, buf, buf, 4U, 10U), EMBR_HAL_INVALID);
    EXPECT_EQ(
        embrHalSpiTransfer(&empty.iface, buf, buf, 4U, 10U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrHalSpiStart(nullptr, buf, buf, 4U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrHalSpiStart(&empty.iface, buf, buf, 4U), EMBR_HAL_INVALID);
    embrHalSpiCancel(nullptr);
    embrHalSpiCancel(&empty.iface);

    FakeSpiBackend const spi(true);
    EXPECT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, buf, buf, 0U, 10U), EMBR_HAL_OK
    );
    EXPECT_EQ(embrHalSpiStart(&spi.obj.iface, buf, buf, 0U), EMBR_HAL_INVALID);

    FakeSpiBackend const noDma(false);
    EXPECT_EQ(
        embrHalSpiStart(&noDma.obj.iface, buf, buf, 4U), EMBR_HAL_UNSUPPORTED
    );
}

TEST(
    HalSpiTest,
    BlockingTransferSupportsFullDuplexAndNullDirections
)
{
    FakeSpiBackend spi(true);
    spi.echoXor = 0x5AU;

    const std::array<uint8_t, 4> tx{0x11U, 0x22U, 0x33U, 0x44U};
    std::array<uint8_t, 4>       rx{};

    // Full duplex
    ASSERT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, tx.data(), rx.data(), 4U, 10U),
        EMBR_HAL_OK
    );
    for (size_t i = 0U; i < 4U; ++i)
    {
        EXPECT_EQ(rx[i], static_cast<uint8_t>(tx[i] ^ 0x5AU));
    }

    // pTx == NULL sends 0xFF
    spi.wireTx.clear();
    rx.fill(0U);
    ASSERT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, nullptr, rx.data(), 4U, 10U),
        EMBR_HAL_OK
    );
    EXPECT_EQ(spi.wireTx, (std::vector<uint8_t>{0xFFU, 0xFFU, 0xFFU, 0xFFU}));
    EXPECT_EQ(rx, (std::array<uint8_t, 4>{0xA5U, 0xA5U, 0xA5U, 0xA5U}));

    // pRx == NULL discards received bytes
    spi.wireTx.clear();
    ASSERT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, tx.data(), nullptr, 4U, 10U),
        EMBR_HAL_OK
    );
    EXPECT_EQ(spi.wireTx, (std::vector<uint8_t>{0x11U, 0x22U, 0x33U, 0x44U}));

    // Both NULL clocks out 0xFF and discards RX
    spi.wireTx.clear();
    ASSERT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, nullptr, nullptr, 3U, 10U),
        EMBR_HAL_OK
    );
    EXPECT_EQ(spi.wireTx, (std::vector<uint8_t>{0xFFU, 0xFFU, 0xFFU}));
}

TEST(
    HalSpiTest,
    DmaSplitsTransfersAboveHardwareLimitAndRejectsConcurrentStart
)
{
    constexpr uint32_t kTotal = 70000U;
    FakeSpiBackend     spi(true, 65535U);
    spi.echoXor = 0xA5U;

    int             doneCount  = 0;
    embrHalStatus_t doneStatus = EMBR_HAL_ERROR;
    struct DoneCtx
    {
        int             *pCount;
        embrHalStatus_t *pStatus;
    } ctx{.pCount = &doneCount, .pStatus = &doneStatus};

    spi.async.doneCb = [](void *pC, embrHalStatus_t st)
    {
        auto const *p = static_cast<DoneCtx *>(pC);
        (*p->pCount)++;
        *p->pStatus = st;
    };
    spi.async.pDoneCtx = &ctx;

    std::vector<uint8_t> tx(kTotal);
    std::vector<uint8_t> rx(kTotal, 0U);
    for (uint32_t i = 0U; i < kTotal; ++i)
    {
        tx[i] = static_cast<uint8_t>((i * 13U) ^ (i >> 8U));
    }

    ASSERT_EQ(
        embrHalSpiStart(&spi.obj.iface, tx.data(), rx.data(), kTotal),
        EMBR_HAL_OK
    );
    // Busy while running
    EXPECT_EQ(
        embrHalSpiStart(&spi.obj.iface, tx.data(), rx.data(), 4U), EMBR_HAL_BUSY
    );
    EXPECT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, tx.data(), rx.data(), 4U, 10U),
        EMBR_HAL_BUSY
    );

    // Chunk 1: 65535 bytes -> re-arms chunk 2 (4465 bytes) without calling doneCb
    EXPECT_EQ(spi.armedChunk.len, 65535U);
    spi.fireChunkIsr(EMBR_HAL_OK);
    EXPECT_EQ(doneCount, 0);
    EXPECT_EQ(spi.chunksArmed, 2);
    EXPECT_EQ(spi.armedChunk.len, kTotal - 65535U);

    // Chunk 2: finishes -> calls doneCb
    spi.fireChunkIsr(EMBR_HAL_OK);
    EXPECT_EQ(doneCount, 1);
    EXPECT_EQ(doneStatus, EMBR_HAL_OK);

    for (uint32_t i = 0U; i < kTotal; ++i)
    {
        ASSERT_EQ(rx[i], static_cast<uint8_t>(tx[i] ^ 0xA5U)) << "at " << i;
    }
}

TEST(
    HalSpiTest,
    StartingNextTransferFromDoneCallbackChainsCleanly
)
{
    constexpr int  kChain = 100;
    FakeSpiBackend spi(true, 65535U);

    struct ChainCtx
    {
        FakeSpiBackend        *pSpi;
        std::array<uint8_t, 8> tx{};
        std::array<uint8_t, 8> rx{};
        int                    completed = 0;
        bool                   bStartOk  = true;
    } ctx{.pSpi = &spi};

    spi.async.doneCb = [](void *pC, embrHalStatus_t st)
    {
        auto *p = static_cast<ChainCtx *>(pC);
        EXPECT_EQ(st, EMBR_HAL_OK);
        p->completed++;
        if (p->completed < kChain)
        {
            p->tx.fill(static_cast<uint8_t>(p->completed));
            if (embrHalSpiStart(
                    &p->pSpi->obj.iface, p->tx.data(), p->rx.data(), 8U
                ) != EMBR_HAL_OK)
            {
                p->bStartOk = false;
            }
        }
    };
    spi.async.pDoneCtx = &ctx;

    ctx.tx.fill(0U);
    ASSERT_EQ(
        embrHalSpiStart(&spi.obj.iface, ctx.tx.data(), ctx.rx.data(), 8U),
        EMBR_HAL_OK
    );
    for (int i = 0; i < kChain; ++i)
    {
        spi.fireChunkIsr(EMBR_HAL_OK);
    }
    EXPECT_TRUE(ctx.bStartOk);
    EXPECT_EQ(ctx.completed, kChain);
    EXPECT_EQ(ctx.rx[0], static_cast<uint8_t>(kChain - 1));
}

TEST(
    HalSpiTest,
    AnErrorOrARefusingDmaEndsTheTransfer
)
{
    std::array<uint8_t, 8> buffer{};
    FakeSpiBackend         spi(true, 4U);
    Done                   done;
    spi.async.doneCb   = &Done::on;
    spi.async.pDoneCtx = &done;

    spi.bRefuse = true;
    EXPECT_EQ(
        embrHalSpiStart(&spi.obj.iface, buffer.data(), nullptr, 8U),
        EMBR_HAL_ERROR
    );
    EXPECT_EQ(done.calls, 0) << "the return value already says so";

    // In the first of two chunks, by the wire; then for the second, by the DMA.
    spi.bRefuse = false;
    ASSERT_EQ(
        embrHalSpiStart(&spi.obj.iface, buffer.data(), nullptr, 8U), EMBR_HAL_OK
    );
    spi.fireChunkIsr(EMBR_HAL_ERROR);
    EXPECT_EQ(done.calls, 1);
    EXPECT_EQ(done.last, EMBR_HAL_ERROR);

    ASSERT_EQ(
        embrHalSpiStart(&spi.obj.iface, buffer.data(), nullptr, 8U), EMBR_HAL_OK
    );
    spi.bRefuse = true;
    spi.fireChunkIsr();
    EXPECT_EQ(done.calls, 2);
    EXPECT_EQ(done.last, EMBR_HAL_ERROR);
    spi.bRefuse = false;
    EXPECT_EQ(
        embrHalSpiTransfer(&spi.obj.iface, nullptr, nullptr, 1U, 0U),
        EMBR_HAL_OK
    ) << "still taken";
}

/* ==== Tests: The Interrupt Everywhere ===================================== */

/**
 * For the bugs where cancel leaves the SPI taken, or where the callback comes after
 * cancel has returned.
 */
TEST(
    HalSpiInterruptTest,
    ACancelledTransferIsOverWhereverTheInterruptComes
)
{
    const int places = OneCore::everywhere(
        [](int at)
        {
            SCOPED_TRACE(at);
            std::array<uint8_t, 8> tx{1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U};
            std::array<uint8_t, 8> rx{};
            FakeSpiBackend         spi(true, 4U);
            Done                   done;
            spi.async.doneCb   = &Done::on;
            spi.async.pDoneCtx = &done;
            const FakeInterrupt interrupt(
                [&]
                {
                    spi.fireChunkIsr(); // Both chunks, if it has the time
                    spi.fireChunkIsr();
                }
            );
            ASSERT_EQ(
                embrHalSpiStart(&spi.obj.iface, tx.data(), rx.data(), 8U),
                EMBR_HAL_OK
            );
            embrHalSpiCancel(&spi.obj.iface);
            const int calls = done.calls;
            EXPECT_LE(calls, 1);
            EXPECT_EQ(rx == tx, calls == 1) << "half a transfer reported";
            EXPECT_FALSE(spi.bHwRunning);

            // An interrupt that was already on its way finds nothing.
            OneCore::get().injectAt = -1;
            spi.fireChunkIsr();
            EXPECT_EQ(done.calls, calls);

            // And the SPI works.
            ASSERT_EQ(
                embrHalSpiStart(&spi.obj.iface, tx.data(), rx.data(), 8U),
                EMBR_HAL_OK
            );
            spi.fireChunkIsr();
            spi.fireChunkIsr();
            EXPECT_EQ(done.calls, calls + 1);
            EXPECT_EQ(rx, tx);
        }
    );
    EXPECT_GE(places, 4);
}

/** For the bug where a callback's next transfer survives the cancel. */
TEST(
    HalSpiInterruptTest,
    CancelAlsoEndsWhatTheCallbackStarted
)
{
    const int places = OneCore::everywhere(
        [](int at)
        {
            SCOPED_TRACE(at);
            FakeSpiBackend spi;
            spi.async.pDoneCtx = &spi;
            spi.async.doneCb   = [](void *pCtx, embrHalStatus_t)
            {
                (void)embrHalSpiStart(
                    &static_cast<FakeSpiBackend *>(pCtx)->obj.iface, nullptr,
                    nullptr, 1U
                );
            };
            const FakeInterrupt interrupt([&] { spi.fireChunkIsr(); });
            ASSERT_EQ(
                embrHalSpiStart(&spi.obj.iface, nullptr, nullptr, 1U),
                EMBR_HAL_OK
            );
            embrHalSpiCancel(&spi.obj.iface);
            if (OneCore::get().places <= OneCore::get().injectAt)
            {
                EXPECT_FALSE(spi.bHwRunning);
                EXPECT_EQ(spi.async.op.gate.mode, EMBR_HAL_ASYNC_IDLE);
            }
            EXPECT_EQ(spi.async.op.gate.callbacks, 0U);
        }
    );
    EXPECT_GE(places, 4);
}

/* ==== Tests: The Interrupt on the Other Core ============================== */

/**
 * For the bugs where cancel returns while the callback still runs on the other core,
 * where an interrupt takes the next transfer for the one that was cancelled, and where
 * cancel comes between taking the SPI and starting its DMA. The callback always starts
 * the next transfer.
 */
TEST(
    HalSpiTwoCoresTest,
    NothingRunsOnceCancelHasReturned
)
{
    FakeSpiBackend spi(true, 16U, FakeSpiBackend::kTwoCorePort);
    struct Owner
    {
        int              value = 0; // Plain: ThreadSanitizer sees unordered use
        bool             bAlive = false;
        int              bad    = 0;
        std::atomic<int> calls{0};
        FakeSpiBackend  *pSpi     = nullptr;
        std::vector<uint8_t> *pRx = nullptr;
    } owner;
    owner.pSpi         = &spi;
    spi.async.pDoneCtx = &owner;
    spi.async.doneCb   = [](void *pCtx, embrHalStatus_t)
    {
        auto *pOwner  = static_cast<Owner *>(pCtx);
        pOwner->bad  += pOwner->bAlive ? 0 : 1;
        pOwner->value++;
        pOwner->calls.fetch_add(1);
        // The next transfer, from the callback: refused once a cancel waits for this.
        std::this_thread::yield();
        (void)embrHalSpiStart(
            &pOwner->pSpi->obj.iface, nullptr, pOwner->pRx->data(), 64U
        );
    };

    {
        const OtherCore other([&] { embrHalSpiAsyncInterrupt(&spi.async); });
        for (int round = 0; round < 1600; ++round)
        {
            // Its own memory in each round: gone after the cancel.
            std::vector<uint8_t> tx(64U, static_cast<uint8_t>(round));
            std::vector<uint8_t> rx(64U);
            owner.pRx        = &rx;
            owner.bAlive     = true;
            const int before = owner.calls.load();
            ASSERT_EQ(
                embrHalSpiStart(&spi.obj.iface, tx.data(), rx.data(), 64U),
                EMBR_HAL_OK
            );
            letOtherCoreRun(round, owner.calls, before);
            embrHalSpiCancel(&spi.obj.iface);
            ASSERT_FALSE(spi.bHwRunning) << "started again behind the cancel";
            owner.bAlive = false;
            owner.value  = 0;
        }
    }
    EXPECT_EQ(owner.bad, 0);
    EXPECT_GT(owner.calls.load(), 100)
        << "hardly any transfer ended: this proves nothing";
}
