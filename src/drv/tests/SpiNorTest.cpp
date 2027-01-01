/**
 * @file SpiNorTest.cpp
 * @brief Host unit tests for `embr::drv_spi_nor` against a fake 25-series SPI
 *        NOR flash chip (JEDEC ID, read, cross-page program, 4 KB / 64 KB
 *        erase, WREN check, busy polling/timeout, protection errors, range and
 *        alignment checks).
 */

/* ==== Library Includes ==================================================== */
#include <embr/drv/spi_nor/spi_nor.h>
#include <embr/hal/system.h>
#include <embr/sim/test_support/FaultPlan.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace
{

/** @brief The time in ms: each look at a busy chip's status takes 10. */
uint32_t g_clockMs = 0U; // NOLINT(readability-identifier-naming)

} // namespace

/** @brief The tick that the driver measures by, on that time. */
uint32_t
embrHalSystemGetTickMs()
{
    return g_clockMs;
}

namespace
{

using embr::test_support::FaultPlan;

/** @brief A bus error that the driver never makes itself. */
constexpr embrHalStatus_t kBusError = EMBR_HAL_NACK;

/* ==== Internal Types ====================================================== */

/**
 * @brief Behavioral 25-series SPI NOR flash model for host testing.
 *
 * Enforces CS framing, WEL, WIP busy countdown, AND-only bit programming,
 * 256-byte page wrap, and rejection of operations while busy or protected.
 */
class FakeSpiNorChip
{
  public:
    explicit FakeSpiNorChip(
        uint8_t mfr = 0xEFU,
        uint8_t typ = 0x40U,
        uint8_t cap = 0x12U // 256 KB
    )
    : manufacturer(mfr), memoryType(typ), capacityCode(cap)
    {
        const uint32_t sz =
            (cap >= 0x0CU && cap <= 0x18U) ? (1U << cap) : 4096U;
        mem.assign(sz, 0xFFU);
    }

    embrHalGpio_t csHal()
    {
        static const embrHalGpioOps_t kOps = {
            .read  = &FakeSpiNorChip::csRead,
            .write = &FakeSpiNorChip::csWrite,
        };
        return embrHalGpio_t{.pOps = &kOps, .pCtx = this};
    }

    /** @brief True if the chip isn't selected. */
    [[nodiscard]] bool isReleased() const
    {
        return m_bCsHigh;
    }

    embrHalSpi_t spiHal()
    {
        static const embrHalSpiOps_t kOps = {
            .transmit    = nullptr,
            .transmitDma = nullptr,
            .transfer    = &FakeSpiNorChip::spiTransfer,
            .start       = nullptr,
            .cancel      = nullptr,
        };
        return embrHalSpi_t{.pOps = &kOps, .pCtx = this};
    }

    embrDrvSpiNorConfig_t config()
    {
        return embrDrvSpiNorConfig_t{
            .spi               = spiHal(),
            .cs                = csHal(),
            .transferTimeoutMs = 100U,
            .programTimeoutMs  = 50U,
            .eraseTimeoutMs    = 200U,
        };
    }

    uint8_t              manufacturer;
    uint8_t              memoryType;
    uint8_t              capacityCode;
    std::vector<uint8_t> mem;
    uint32_t             busyPollsToClear = 2U;
    uint32_t             busyRemaining    = 0U;
    bool                 bRejectWren      = false;
    bool                 bProtected       = false;
    bool                 bHangBusy        = false;
    FaultPlan            faults;
    int                  sectorErases = 0;
    int                  blockErases  = 0;
    int                  pagePrograms = 0;
    int                  pageWraps    = 0;

  private:
    bool                 m_bCsHigh = true;
    bool                 m_bWel    = false;
    std::vector<uint8_t> m_cmdBuf;
    uint32_t             m_readAddr = 0U;

    static bool csRead(
        void *pCtx
    )
    {
        return static_cast<FakeSpiNorChip *>(pCtx)->m_bCsHigh;
    }

    static void csWrite(
        void *pCtx,
        bool  bHigh
    )
    {
        auto *pSelf = static_cast<FakeSpiNorChip *>(pCtx);
        if (pSelf->m_bCsHigh && !bHigh)
        {
            pSelf->m_cmdBuf.clear();
        }
        else if (!pSelf->m_bCsHigh && bHigh)
        {
            pSelf->commitOnCsRise();
        }
        pSelf->m_bCsHigh = bHigh;
    }

    void commitOnCsRise()
    {
        if (m_cmdBuf.empty())
        {
            return;
        }
        const uint8_t op = m_cmdBuf[0];
        if (busyRemaining > 0U && op != 0x05U)
        {
            return;
        }
        if (op == 0x06U && m_cmdBuf.size() == 1U)
        {
            if (!bRejectWren)
            {
                m_bWel = true;
            }
        }
        else if (op == 0x02U && m_cmdBuf.size() >= 5U && m_bWel)
        {
            if (bProtected)
            {
                // Protected page: operation ignored, WEL remains set.
                return;
            }
            const uint32_t addr   = (uint32_t{m_cmdBuf[1]} << 16U) |
                                    (uint32_t{m_cmdBuf[2]} << 8U) |
                                    uint32_t{m_cmdBuf[3]};
            const uint32_t base   = addr & ~0xFFU;
            uint32_t       offset = addr & 0xFFU;
            if (m_cmdBuf.size() - 4U > 256U)
            {
                pageWraps++;
            }
            for (size_t i = 4U; i < m_cmdBuf.size(); ++i)
            {
                const uint32_t idx  = (base | (offset & 0xFFU)) % mem.size();
                mem[idx]           &= m_cmdBuf[i];
                offset++;
            }
            m_bWel        = false;
            busyRemaining = busyPollsToClear;
            pagePrograms++;
        }
        else if (op == 0x20U && m_cmdBuf.size() == 4U && m_bWel)
        {
            if (bProtected)
            {
                return;
            }
            const uint32_t addr =
                ((uint32_t{m_cmdBuf[1]} << 16U) |
                 (uint32_t{m_cmdBuf[2]} << 8U) | uint32_t{m_cmdBuf[3]}) &
                ~0xFFFU;
            std::memset(mem.data() + (addr % mem.size()), 0xFF, 4096U);
            m_bWel        = false;
            busyRemaining = busyPollsToClear;
            sectorErases++;
        }
        else if (op == 0xD8U && m_cmdBuf.size() == 4U && m_bWel)
        {
            if (bProtected)
            {
                return;
            }
            const uint32_t addr =
                ((uint32_t{m_cmdBuf[1]} << 16U) |
                 (uint32_t{m_cmdBuf[2]} << 8U) | uint32_t{m_cmdBuf[3]}) &
                ~0xFFFFU;
            std::memset(mem.data() + (addr % mem.size()), 0xFF, 65536U);
            m_bWel        = false;
            busyRemaining = busyPollsToClear;
            blockErases++;
        }
    }

    // One case for each of the chip's commands.
    // NOLINTNEXTLINE(readability-function-cognitive-complexity)
    static embrHalStatus_t spiTransfer(
        void          *pCtx,
        const uint8_t *pTx,
        uint8_t       *pRx,
        uint32_t       len,
        uint32_t       timeoutMs
    )
    {
        (void)timeoutMs;
        auto *pSelf = static_cast<FakeSpiNorChip *>(pCtx);
        if (const auto error = pSelf->faults.next("transfer"))
        {
            return static_cast<embrHalStatus_t>(*error);
        }
        for (uint32_t i = 0U; i < len; ++i)
        {
            const uint8_t txByte = (pTx != nullptr) ? pTx[i] : 0xFFU;
            uint8_t       rxByte = 0xFFU;
            if (!pSelf->m_bCsHigh)
            {
                pSelf->m_cmdBuf.push_back(txByte);
                const size_t  pos = pSelf->m_cmdBuf.size() - 1U;
                const uint8_t op  = pSelf->m_cmdBuf[0];
                if (op == 0x05U && pos >= 1U)
                {
                    if (pSelf->busyRemaining > 0U)
                    {
                        g_clockMs += 10U;
                        if (!pSelf->bHangBusy)
                        {
                            pSelf->busyRemaining--;
                        }
                    }
                    const bool bBusy =
                        (pSelf->busyRemaining > 0U) || pSelf->bHangBusy;
                    rxByte = static_cast<uint8_t>(
                        (bBusy ? 0x01U : 0x00U) |
                        (pSelf->m_bWel ? 0x02U : 0x00U)
                    );
                }
                else if (pSelf->busyRemaining == 0U && !pSelf->bHangBusy)
                {
                    if (op == 0x9FU)
                    {
                        if (pos == 1U)
                        {
                            rxByte = pSelf->manufacturer;
                        }
                        else if (pos == 2U)
                        {
                            rxByte = pSelf->memoryType;
                        }
                        else if (pos == 3U)
                        {
                            rxByte = pSelf->capacityCode;
                        }
                    }
                    else if (op == 0x03U)
                    {
                        if (pos == 3U)
                        {
                            pSelf->m_readAddr =
                                (uint32_t{pSelf->m_cmdBuf[1]} << 16U) |
                                (uint32_t{pSelf->m_cmdBuf[2]} << 8U) |
                                uint32_t{pSelf->m_cmdBuf[3]};
                        }
                        else if (pos >= 4U)
                        {
                            rxByte =
                                pSelf->mem
                                    [pSelf->m_readAddr % pSelf->mem.size()];
                            pSelf->m_readAddr++;
                        }
                    }
                }
            }
            if (pRx != nullptr)
            {
                pRx[i] = rxByte;
            }
        }
        return EMBR_HAL_OK;
    }
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    DrvSpiNorTest,
    IdentifiesChipAndDecodesCapacityUpTo16Mb
)
{
    FakeSpiNorChip  chip(0xEFU, 0x40U, 0x18U); // 16 MB
    embrDrvSpiNor_t dev{};
    const auto      cfg = chip.config();
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    embrDrvSpiNorInfo_t info{};
    ASSERT_EQ(embrDrvSpiNorGetInfo(&dev, &info), EMBR_HAL_OK);
    EXPECT_EQ(info.manufacturer, 0xEFU);
    EXPECT_EQ(info.memoryType, 0x40U);
    EXPECT_EQ(info.capacityCode, 0x18U);
    EXPECT_EQ(info.sizeBytes, 16U * 1024U * 1024U);
    EXPECT_EQ(info.pageBytes, 256U);
    EXPECT_EQ(info.sectorBytes, 4096U);
    EXPECT_EQ(info.blockBytes, 65536U);
}

TEST(
    DrvSpiNorTest,
    RejectsMissingInvalidOrOver16MbJedecId
)
{
    for (const auto &[mfr, cap] : std::array<std::pair<uint8_t, uint8_t>, 4>{
             {{0x00U, 0x16U}, {0xFFU, 0x16U}, {0xEFU, 0x0BU}, {0xEFU, 0x19U}},
         })
    {
        FakeSpiNorChip  chip(mfr, 0x40U, cap);
        embrDrvSpiNor_t dev{};
        const auto      cfg = chip.config();
        EXPECT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_ERROR);
    }
}

TEST(
    DrvSpiNorTest,
    ProgramsAcross256BytePageBoundariesAndReadsBack
)
{
    FakeSpiNorChip  chip(0xEFU, 0x40U, 0x12U); // 256 KB
    embrDrvSpiNor_t dev{};
    const auto      cfg = chip.config();
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    // Start at offset 200 and write 600 bytes -> spans 3 pages (56 + 256 + 288 -> 56 + 256 + 256 + 32 = 4 pages).
    constexpr uint32_t   kOff = 200U;
    constexpr uint32_t   kLen = 600U;
    std::vector<uint8_t> tx(kLen);
    for (uint32_t i = 0U; i < kLen; ++i)
    {
        tx[i] = static_cast<uint8_t>((i * 11U) ^ 0x5AU);
    }

    ASSERT_EQ(embrDrvSpiNorProgram(&dev, kOff, tx.data(), kLen), EMBR_HAL_OK);
    EXPECT_EQ(chip.pagePrograms, 4);
    EXPECT_EQ(chip.pageWraps, 0);

    std::vector<uint8_t> rx(kLen, 0U);
    ASSERT_EQ(embrDrvSpiNorRead(&dev, kOff, rx.data(), kLen), EMBR_HAL_OK);
    EXPECT_EQ(rx, tx);

    // Bytes immediately before and after stay erased (0xFF).
    uint8_t guard = 0U;
    ASSERT_EQ(embrDrvSpiNorRead(&dev, kOff - 1U, &guard, 1U), EMBR_HAL_OK);
    EXPECT_EQ(guard, 0xFFU);
    ASSERT_EQ(embrDrvSpiNorRead(&dev, kOff + kLen, &guard, 1U), EMBR_HAL_OK);
    EXPECT_EQ(guard, 0xFFU);
}

TEST(
    DrvSpiNorTest,
    Erases4KbSectorsAnd64KbBlocks
)
{
    FakeSpiNorChip  chip(0xEFU, 0x40U, 0x12U); // 256 KB
    embrDrvSpiNor_t dev{};
    const auto      cfg = chip.config();
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    // Fill flash with zeroes to verify erase restores 0xFF.
    std::ranges::fill(chip.mem, 0x00U);

    // Single 4 KB sector erase.
    ASSERT_EQ(embrDrvSpiNorEraseSector(&dev, 4096U), EMBR_HAL_OK);
    EXPECT_EQ(chip.sectorErases, 1);
    EXPECT_EQ(chip.mem[4095U], 0x00U);
    EXPECT_EQ(chip.mem[4096U], 0xFFU);
    EXPECT_EQ(chip.mem[8191U], 0xFFU);
    EXPECT_EQ(chip.mem[8192U], 0x00U);

    // Single 64 KB block erase.
    ASSERT_EQ(embrDrvSpiNorEraseBlock(&dev, 65536U), EMBR_HAL_OK);
    EXPECT_EQ(chip.blockErases, 1);
    EXPECT_EQ(chip.mem[65535U], 0x00U);
    EXPECT_EQ(chip.mem[65536U], 0xFFU);
    EXPECT_EQ(chip.mem[131071U], 0xFFU);
    EXPECT_EQ(chip.mem[131072U], 0x00U);

    // Mixed range erase: 4 KB + 64 KB + 4 KB at [126976, 200704) -> 1 sector + 1 block + 1 sector.
    chip.sectorErases = 0;
    chip.blockErases  = 0;
    ASSERT_EQ(
        embrDrvSpiNorErase(&dev, 126976U, 4096U + 65536U + 4096U), EMBR_HAL_OK
    );
    EXPECT_EQ(chip.sectorErases, 2);
    EXPECT_EQ(chip.blockErases, 1);
}

TEST(
    DrvSpiNorTest,
    ChecksRangeAlignmentAndOverflowAsInHalFlash
)
{
    FakeSpiNorChip  chip(0xEFU, 0x40U, 0x12U); // 256 KB
    embrDrvSpiNor_t dev{};
    const auto      cfg = chip.config();
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    std::array<uint8_t, 8> buf{};
    const uint32_t         sz = 256U * 1024U;

    // Out-of-range and overflow
    EXPECT_EQ(embrDrvSpiNorRead(&dev, sz, buf.data(), 1U), EMBR_HAL_INVALID);
    EXPECT_EQ(
        embrDrvSpiNorRead(&dev, 0xFFFFFFFCU, buf.data(), 8U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrDrvSpiNorRead(&dev, 0U, nullptr, 4U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorRead(&dev, 0U, buf.data(), 0U), EMBR_HAL_OK);

    EXPECT_EQ(
        embrDrvSpiNorProgram(&dev, sz - 4U, buf.data(), 8U), EMBR_HAL_INVALID
    );
    EXPECT_EQ(embrDrvSpiNorProgram(&dev, 0U, nullptr, 4U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorProgram(&dev, 0U, buf.data(), 0U), EMBR_HAL_OK);

    // Alignment
    EXPECT_EQ(embrDrvSpiNorEraseSector(&dev, 1U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorEraseSector(&dev, sz), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorEraseBlock(&dev, 4096U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorEraseBlock(&dev, sz), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, 0U, 4097U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, 1024U, 4096U), EMBR_HAL_INVALID);
    EXPECT_EQ(embrDrvSpiNorErase(&dev, 0U, 0U), EMBR_HAL_OK);
    EXPECT_EQ(chip.sectorErases, 0);
    EXPECT_EQ(chip.blockErases, 0);

    // Uninitialized device
    embrDrvSpiNor_t const uninit{};
    EXPECT_EQ(embrDrvSpiNorRead(&uninit, 0U, buf.data(), 1U), EMBR_HAL_INVALID);
}

TEST(
    DrvSpiNorTest,
    ReportsWrenFailureBusyTimeoutAndProtection
)
{
    FakeSpiNorChip  chip(0xEFU, 0x40U, 0x12U);
    embrDrvSpiNor_t dev{};
    const auto      cfg = chip.config();
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    const std::array<uint8_t, 4> data{1U, 2U, 3U, 4U};

    // WREN check fails when chip does not latch WEL
    chip.bRejectWren = true;
    EXPECT_EQ(embrDrvSpiNorProgram(&dev, 0U, data.data(), 4U), EMBR_HAL_ERROR);
    chip.bRejectWren = false;

    // Protected region leaves WEL set -> reported as EMBR_HAL_ERROR
    chip.bProtected = true;
    EXPECT_EQ(embrDrvSpiNorProgram(&dev, 0U, data.data(), 4U), EMBR_HAL_ERROR);
    chip.bProtected = false;

    // Busy timeout when WIP never clears
    chip.bHangBusy     = true;
    chip.busyRemaining = 0U;
    EXPECT_EQ(embrDrvSpiNorEraseSector(&dev, 0U), EMBR_HAL_BUSY);

    // Busy timeout during polling after program starts
    chip.bHangBusy = false;
    chip.busyPollsToClear =
        100U; // 100 * 10 ms = 1000 ms > 50 ms program timeout
    EXPECT_EQ(
        embrDrvSpiNorProgram(&dev, 0U, data.data(), 4U), EMBR_HAL_TIMEOUT
    );
    chip.busyRemaining    = 0U;
    chip.busyPollsToClear = 2U;
}

/** Each transfer of each function fails once. */
TEST(
    DrvSpiNorTest,
    ReportsABusErrorInAnyTransferAndWorksAgainAfterIt
)
{
    FakeSpiNorChip           chip(0xEFU, 0x40U, 0x12U);
    embrDrvSpiNor_t          dev{};
    const auto               cfg = chip.config();
    std::array<uint8_t, 300> data{}; // Two pages
    embrDrvSpiNorInfo_t      info{};
    uint8_t                  status = 0U;
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);

    struct Case
    {
        const char                      *pName;
        std::function<embrHalStatus_t()> run;
    };
    const std::array<Case, 6> cases{
        {
            {
                .pName = "init",
                .run   = [&] { return embrDrvSpiNorInit(&dev, &cfg); },
            },
            {
                .pName = "status",
                .run   = [&] { return embrDrvSpiNorReadStatus(&dev, &status); },
            },
            {
                .pName = "read",
                .run =
                    [&]
                {
                    return embrDrvSpiNorRead(
                        &dev, 0U, data.data(), data.size()
                    );
                },
            },
            {
                .pName = "program",
                .run =
                    [&]
                {
                    return embrDrvSpiNorProgram(
                        &dev, 0U, data.data(), data.size()
                    );
                },
            },
            {
                .pName = "erase sector",
                .run   = [&] { return embrDrvSpiNorEraseSector(&dev, 0U); },
            },
            {
                .pName = "erase",
                .run   = [&] { return embrDrvSpiNorErase(&dev, 0U, 8192U); },
            },
        },
    };
    for (const Case &test : cases)
    {
        chip.faults.reset();
        ASSERT_EQ(test.run(), EMBR_HAL_OK) << test.pName;
        const size_t calls = chip.faults.calls("transfer");
        for (size_t call = 1U; call <= calls; ++call)
        {
            chip.faults.reset();
            chip.faults.failCall("transfer", call, kBusError);
            EXPECT_EQ(test.run(), kBusError) << test.pName << ' ' << call;
            EXPECT_TRUE(chip.isReleased()) << test.pName << ' ' << call;
            chip.busyRemaining = 0U; // What it had begun ends.
            EXPECT_EQ(test.run(), EMBR_HAL_OK) << test.pName << ' ' << call;
        }
    }

    chip.faults.reset();
    chip.faults.failCall("transfer", 2U, kBusError);
    EXPECT_EQ(embrDrvSpiNorInit(&dev, &cfg), kBusError);
    EXPECT_EQ(embrDrvSpiNorGetInfo(&dev, &info), EMBR_HAL_INVALID);
}

TEST(
    DrvSpiNorTest,
    ReportsAChipThatIsStillBusy
)
{
    FakeSpiNorChip         chip(0xEFU, 0x40U, 0x12U);
    embrDrvSpiNor_t        dev{};
    const auto             cfg = chip.config();
    std::array<uint8_t, 4> data{};
    chip.busyRemaining = 5U;
    EXPECT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_BUSY);
    chip.busyRemaining = 0U;
    ASSERT_EQ(embrDrvSpiNorInit(&dev, &cfg), EMBR_HAL_OK);
    chip.busyRemaining = 5U;
    EXPECT_EQ(embrDrvSpiNorRead(&dev, 0U, data.data(), 4U), EMBR_HAL_BUSY);
}
