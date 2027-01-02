/**
 * @file Dwc2Test.cpp
 * @brief Register-stubbed unit tests for `embr::lite_dwc2` (both the
 *        `embrHalUsbPcdOps_t` adapter and the minimal CDC-ACM transport).
 */

/* ==== Library Includes ==================================================== */
#include <embr/lite/dwc2/dwc2.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

constexpr uintptr_t kFakeDwc2Base = 0x50000000U;

constexpr uint32_t kRegGrstctl  = 0x010U;
constexpr uint32_t kRegGintsts  = 0x014U;
constexpr uint32_t kRegGrxstsp  = 0x020U;
constexpr uint32_t kRegGrxfsiz  = 0x024U;
constexpr uint32_t kRegDieptxf0 = 0x028U;
constexpr uint32_t kRegGccfg    = 0x038U;
constexpr uint32_t kRegCid      = 0x03CU;
constexpr uint32_t kRegDieptxf1 = 0x104U;
constexpr uint32_t kRegDieptxf2 = 0x108U;
constexpr uint32_t kRegDcfg     = 0x800U;
constexpr uint32_t kRegDctl     = 0x804U;
constexpr uint32_t kRegDaint    = 0x818U;

constexpr uint32_t kGrstctlCsrst   = 1UL << 0U;
constexpr uint32_t kGrstctlRxfflsh = 1UL << 4U;
constexpr uint32_t kGrstctlTxfflsh = 1UL << 5U;
constexpr uint32_t kGrstctlAhbidl  = 1UL << 31U;

constexpr uint32_t kGintstsRxflvl  = 1UL << 4U;
constexpr uint32_t kGintstsUsbsusp = 1UL << 11U;
constexpr uint32_t kGintstsUsbrst  = 1UL << 12U;
constexpr uint32_t kGintstsEnumdne = 1UL << 13U;
constexpr uint32_t kGintstsIepint  = 1UL << 18U;
constexpr uint32_t kGintstsOepint  = 1UL << 19U;
constexpr uint32_t kGintstsWkuint  = 1UL << 31U;

constexpr uint32_t kDiepintXfrc = 1UL << 0U;
constexpr uint32_t kDoepintXfrc = 1UL << 0U;
constexpr uint32_t kDoepintStup = 1UL << 3U;

struct FakeDwc2Hw
{
    struct RxItem
    {
        uint8_t              ep     = 0U;
        uint8_t              pktSts = 0U;
        std::vector<uint8_t> bytes;
    };

    std::unordered_map<uint32_t, uint32_t> regs;
    std::deque<RxItem>                     rxQueue;
    std::deque<uint32_t>                   currentRxWords;
    std::array<std::vector<uint8_t>, 4>    txCaptured;
    std::array<std::vector<uint8_t>, 4>    txPendingPacket;
    std::array<uint32_t, 4>                txPendingSize{};
    uint32_t                               nowTick = 1U;
    uint32_t uid[3]    = {0x12345678U, 0x9ABCDEF0U, 0x0F1E2D3CU};
    bool     bIrqState = false;
    /** The size of every packet sent, by endpoint. */
    std::array<std::vector<uint32_t>, 4> txSizes;
    /** Bits of GRSTCTL that never clear, as when the core hangs. */
    uint32_t grstctlStuck = 0U;
    /** Taken from nowMs(), as an interrupt would be during a wait. */
    embrLiteDwc2Cdc_t *pInterrupted = nullptr;

    FakeDwc2Hw()
    {
        regs[kRegCid]     = 0x00001200U;
        regs[kRegGrstctl] = kGrstctlAhbidl;
    }

    static FakeDwc2Hw &fromCtx(
        void *pCtx
    )
    {
        return *static_cast<FakeDwc2Hw *>(pCtx);
    }

    static uint32_t nowMs(
        void *pCtx
    )
    {
        auto &hw = fromCtx(pCtx);
        if (hw.pInterrupted != nullptr)
        {
            embrLiteDwc2CdcIrqHandler(hw.pInterrupted);
        }
        return hw.nowTick++;
    }

    static void delayMs(
        void    *pCtx,
        uint32_t ms
    )
    {
        fromCtx(pCtx).nowTick += ms;
    }

    static void irqEnable(
        void *pCtx,
        bool  bEnable
    )
    {
        fromCtx(pCtx).bIrqState = bEnable;
    }

    static void getUid(
        void    *pCtx,
        uint32_t uidOut[3]
    )
    {
        const auto &hw = fromCtx(pCtx);
        uidOut[0]      = hw.uid[0];
        uidOut[1]      = hw.uid[1];
        uidOut[2]      = hw.uid[2];
    }

    static uint32_t regRead(
        void     *pCtx,
        uintptr_t addr
    )
    {
        auto      &hw  = fromCtx(pCtx);
        const auto off = static_cast<uint32_t>(addr - kFakeDwc2Base);
        if (off == kRegGrxstsp)
        {
            if (hw.rxQueue.empty())
            {
                return 0U;
            }
            const RxItem item = std::move(hw.rxQueue.front());
            hw.rxQueue.pop_front();
            hw.currentRxWords.clear();
            for (size_t i = 0U; i < item.bytes.size(); i += 4U)
            {
                uint32_t word = 0U;
                for (size_t b = 0U; (b < 4U) && ((i + b) < item.bytes.size());
                     ++b)
                {
                    word |= static_cast<uint32_t>(item.bytes[i + b])
                            << (8U * b);
                }
                hw.currentRxWords.push_back(word);
            }
            return static_cast<uint32_t>(item.ep) |
                   (static_cast<uint32_t>(item.bytes.size()) << 4U) |
                   (static_cast<uint32_t>(item.pktSts) << 17U);
        }
        if (off == 0x1000U)
        {
            if (hw.currentRxWords.empty())
            {
                return 0U;
            }
            const uint32_t w = hw.currentRxWords.front();
            hw.currentRxWords.pop_front();
            return w;
        }
        return hw.regs[off];
    }

    static void regWrite(
        void     *pCtx,
        uintptr_t addr,
        uint32_t  value
    )
    {
        auto      &hw  = fromCtx(pCtx);
        const auto off = static_cast<uint32_t>(addr - kFakeDwc2Base);
        if (off == kRegGrstctl)
        {
            // Self-clear CSRST / TXFFLSH / RXFFLSH immediately.
            hw.regs[off] =
                (value & ~(kGrstctlCsrst | kGrstctlTxfflsh | kGrstctlRxfflsh)) |
                kGrstctlAhbidl | (value & hw.grstctlStuck);
            return;
        }
        if (off == kRegGintsts)
        {
            hw.regs[off] &= ~value;
            return;
        }
        for (uint32_t ep = 0U; ep < 4U; ++ep)
        {
            if (off == (0x908U + (0x20U * ep)) ||
                off == (0xB08U + (0x20U * ep)))
            {
                hw.regs[off] &= ~value;
                if (off == (0x908U + (0x20U * ep)) &&
                    (hw.regs[off] & kDiepintXfrc) == 0U)
                {
                    hw.regs[kRegDaint] &= ~(1UL << ep);
                }
                if (off == (0xB08U + (0x20U * ep)) &&
                    (hw.regs[off] & (kDoepintXfrc | kDoepintStup)) == 0U)
                {
                    hw.regs[kRegDaint] &= ~(1UL << (16U + ep));
                }
                return;
            }
            if (off == (0x910U + (0x20U * ep)))
            {
                hw.regs[off]         = value;
                hw.txPendingSize[ep] = value & 0x7FFFFUL;
                hw.txPendingPacket[ep].clear();
                hw.txSizes[ep].push_back(hw.txPendingSize[ep]);
                if (hw.txPendingSize[ep] == 0U)
                {
                    hw.regs[0x908U + (0x20U * ep)] |= kDiepintXfrc;
                    hw.regs[kRegDaint]             |= (1UL << ep);
                    hw.regs[kRegGintsts]           |= kGintstsIepint;
                }
                return;
            }
            if (off == (0x1000U + (0x1000U * ep)))
            {
                const uint32_t target = hw.txPendingSize[ep];
                for (uint32_t b = 0U;
                     b < 4U && hw.txPendingPacket[ep].size() < target; ++b)
                {
                    hw.txPendingPacket[ep].push_back(
                        static_cast<uint8_t>((value >> (8U * b)) & 0xFFU)
                    );
                }
                if (hw.txPendingPacket[ep].size() >= target)
                {
                    hw.txCaptured[ep].insert(
                        hw.txCaptured[ep].end(), hw.txPendingPacket[ep].begin(),
                        hw.txPendingPacket[ep].end()
                    );
                    hw.regs[0x908U + (0x20U * ep)] |= kDiepintXfrc;
                    hw.regs[kRegDaint]             |= (1UL << ep);
                    hw.regs[kRegGintsts]           |= kGintstsIepint;
                }
                return;
            }
        }
        hw.regs[off] = value;
    }

    embrLiteDwc2Platform_t platform()
    {
        return {
            .pCtx      = this,
            .nowMs     = &FakeDwc2Hw::nowMs,
            .delayMs   = &FakeDwc2Hw::delayMs,
            .irqEnable = &FakeDwc2Hw::irqEnable,
            .getUid    = &FakeDwc2Hw::getUid,
            .regRead   = &FakeDwc2Hw::regRead,
            .regWrite  = &FakeDwc2Hw::regWrite,
        };
    }

    void pushSetup(
        embrLiteDwc2Cdc_t            *pCdc,
        const std::array<uint8_t, 8> &setup
    )
    {
        rxQueue.push_back(
            RxItem{
                .ep     = 0U,
                .pktSts = 6U,
                .bytes  = {setup.begin(), setup.end()},
            }
        );
        regs[kRegGintsts] |= kGintstsRxflvl;
        embrLiteDwc2CdcIrqHandler(pCdc);
        regs[0xB08U]      |= kDoepintStup;
        regs[kRegDaint]   |= (1UL << 16U);
        regs[kRegGintsts] |= kGintstsOepint;
        embrLiteDwc2CdcIrqHandler(pCdc);
    }

    void drainEp0In(
        embrLiteDwc2Cdc_t *pCdc
    )
    {
        for (int i = 0; i < 8 && (regs[kRegGintsts] & kGintstsIepint) != 0U;
             ++i)
        {
            embrLiteDwc2CdcIrqHandler(pCdc);
        }
    }
};

struct PcdEvents
{
    int                  resets   = 0;
    int                  suspends = 0;
    int                  resumes  = 0;
    std::vector<uint8_t> setupPkt;
    std::vector<uint8_t> dataInEps;
    std::vector<uint8_t> dataOutEps;

    static void onReset(
        void *pCtx
    )
    {
        static_cast<PcdEvents *>(pCtx)->resets++;
    }
    static void onSuspend(
        void *pCtx
    )
    {
        static_cast<PcdEvents *>(pCtx)->suspends++;
    }
    static void onResume(
        void *pCtx
    )
    {
        static_cast<PcdEvents *>(pCtx)->resumes++;
    }
    static void onSetup(
        void         *pCtx,
        const uint8_t setup[8]
    )
    {
        static_cast<PcdEvents *>(pCtx)->setupPkt.assign(setup, setup + 8);
    }
    static void onDataIn(
        void   *pCtx,
        uint8_t epNum
    )
    {
        static_cast<PcdEvents *>(pCtx)->dataInEps.push_back(epNum);
    }
    static void onDataOut(
        void   *pCtx,
        uint8_t epNum
    )
    {
        static_cast<PcdEvents *>(pCtx)->dataOutEps.push_back(epNum);
    }

    static embrHalUsbPcdCallbacks_t callbacks()
    {
        return {
            .onReset      = &PcdEvents::onReset,
            .onDisconnect = nullptr,
            .onSuspend    = &PcdEvents::onSuspend,
            .onResume     = &PcdEvents::onResume,
            .onSetup      = &PcdEvents::onSetup,
            .onDataIn     = &PcdEvents::onDataIn,
            .onDataOut    = &PcdEvents::onDataOut,
        };
    }
};

} // namespace

TEST(
    LiteDwc2Test,
    PcdFifoAllocationMultiPacketTxAndIrqDispatch
)
{
    FakeDwc2Hw hw;
    PcdEvents  ev;
    const auto cbs  = PcdEvents::callbacks();
    const auto plat = hw.platform();

    const embrHalUsbPcdConfig_t pcdCfg = {
        .usb        = EMBR_HAL_USB_OTG_FS,
        .pinDm      = {},
        .pinDp      = {},
        .irqPrio    = 6U,
        .pCallbacks = &cbs,
        .pCbCtx     = &ev,
    };
    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = kFakeDwc2Base,
        .rxFifoWords    = 128U,
        .txFifoWords    = {32U, 128U, 16U, 0U},
        .bInternalPhy   = true,
        .bHighSpeedCore = false,
        .epCount        = 4U,
        .gccfgValue     = 0x00210000U,
        .trdt           = 6U,
    };

    embrHalUsbPcdObj_t obj{};
    ASSERT_TRUE(embrLiteDwc2PcdInit(&obj, &pcdCfg, &dwcCfg, &plat));
    ASSERT_TRUE(obj.iface.pOps->isHwPresent(obj.iface.pCtx));
    ASSERT_TRUE(obj.iface.pOps->start(obj.iface.pCtx));

    // Verify FIFO allocation offsets.
    EXPECT_EQ(hw.regs[kRegGrxfsiz], 128U);
    EXPECT_EQ(hw.regs[kRegDieptxf0], (32U << 16U) | 128U);
    EXPECT_EQ(hw.regs[kRegDieptxf1], (128U << 16U) | 160U);
    EXPECT_EQ(hw.regs[kRegDieptxf2], (16U << 16U) | 288U);
    EXPECT_EQ(hw.regs[kRegGccfg], 0x00210000U);
    EXPECT_EQ(hw.regs[kRegDctl] & 0x2U, 0U); // soft-connected

    // Reset + ENUMDNE.
    hw.regs[kRegGintsts] |= kGintstsUsbrst | kGintstsEnumdne;
    embrLiteDwc2PcdIrqHandler(&obj);
    EXPECT_EQ(ev.resets, 1);

    // Open EP1 IN/OUT and set address.
    obj.iface.pOps->setAddress(obj.iface.pCtx, 7U);
    EXPECT_EQ((hw.regs[kRegDcfg] >> 4U) & 0x7FU, 7U);
    obj.iface.pOps->epOpen(
        obj.iface.pCtx, 0x81U, 64U, EMBR_HAL_USB_EP_TYPE_BULK
    );
    obj.iface.pOps->epOpen(
        obj.iface.pCtx, 0x01U, 64U, EMBR_HAL_USB_EP_TYPE_BULK
    );

    // Multi-packet IN transfer (130 bytes -> 64 + 64 + 2).
    std::vector<uint8_t> txBuf(130U);
    for (size_t i = 0U; i < txBuf.size(); ++i)
    {
        txBuf[i] = static_cast<uint8_t>(i ^ 0x5AU);
    }
    ASSERT_TRUE(
        obj.iface.pOps->epTransmit(obj.iface.pCtx, 0x81U, txBuf.data(), 130U)
    );
    embrLiteDwc2PcdIrqHandler(&obj);
    embrLiteDwc2PcdIrqHandler(&obj);
    embrLiteDwc2PcdIrqHandler(&obj);
    EXPECT_EQ(hw.txCaptured[1], txBuf);
    ASSERT_EQ(ev.dataInEps.size(), 1U);
    EXPECT_EQ(ev.dataInEps[0], 1U);

    // Bulk OUT RX.
    std::array<uint8_t, 64> rxBuf{};
    ASSERT_TRUE(
        obj.iface.pOps->epReceive(obj.iface.pCtx, 0x01U, rxBuf.data(), 64U)
    );
    hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{
            .ep     = 1U,
            .pktSts = 2U,
            .bytes  = {0xAAU, 0xBBU, 0xCCU},
        }
    );
    hw.regs[kRegGintsts] |= kGintstsRxflvl;
    embrLiteDwc2PcdIrqHandler(&obj);
    hw.regs[0xB08U + 0x20U] |= kDoepintXfrc;
    hw.regs[kRegDaint]      |= (1UL << 17U);
    hw.regs[kRegGintsts]    |= kGintstsOepint;
    embrLiteDwc2PcdIrqHandler(&obj);
    EXPECT_EQ(obj.iface.pOps->epGetRxCount(obj.iface.pCtx, 0x01U), 3U);
    EXPECT_EQ(rxBuf[0], 0xAAU);
    EXPECT_EQ(rxBuf[2], 0xCCU);

    // Suspend + Resume.
    hw.regs[kRegGintsts] |= kGintstsUsbsusp;
    embrLiteDwc2PcdIrqHandler(&obj);
    hw.regs[kRegGintsts] |= kGintstsWkuint;
    embrLiteDwc2PcdIrqHandler(&obj);
    EXPECT_EQ(ev.suspends, 1);
    EXPECT_EQ(ev.resumes, 1);
}

TEST(
    LiteDwc2Test,
    CdcEnumerationTouchSuspendResumeAndData
)
{
    FakeDwc2Hw hw;
    const auto plat = hw.platform();

    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = kFakeDwc2Base,
        .rxFifoWords    = 128U,
        .txFifoWords    = {16U, 64U, 16U, 0U},
        .bInternalPhy   = true,
        .bHighSpeedCore = false,
        .epCount        = 4U,
        .gccfgValue     = 0x00210000U,
        .trdt           = 6U,
    };
    const embrLiteDwc2Identity_t identity = {
        .vid           = 0x1209U,
        .pid           = 0x4D58U,
        .bcdDevice     = 0x0200U,
        .pManufacturer = "Embr",
        .pProduct      = "Embr CDC",
        .pSerialPrefix = "EMBR-",
    };

    embrLiteDwc2Cdc_t cdc{};
    ASSERT_TRUE(embrLiteDwc2CdcStart(&cdc, &dwcCfg, &identity, &plat));

    // Bus reset + ENUMDNE.
    hw.regs[kRegGintsts] |= kGintstsUsbrst | kGintstsEnumdne;
    embrLiteDwc2CdcIrqHandler(&cdc);

    // GET_DESCRIPTOR(DEVICE).
    hw.pushSetup(&cdc, {0x80U, 0x06U, 0x00U, 0x01U, 0x00U, 0x00U, 18U, 0x00U});
    hw.drainEp0In(&cdc);
    ASSERT_EQ(hw.txCaptured[0].size(), 18U);
    EXPECT_EQ(hw.txCaptured[0][8], 0x09U);
    EXPECT_EQ(hw.txCaptured[0][9], 0x12U);
    hw.txCaptured[0].clear();

    // GET_DESCRIPTOR(STRING 3 = serial number).
    hw.pushSetup(&cdc, {0x80U, 0x06U, 0x03U, 0x03U, 0x09U, 0x04U, 64U, 0x00U});
    hw.drainEp0In(&cdc);
    ASSERT_GT(hw.txCaptured[0].size(), 10U);
    std::string serial;
    for (size_t i = 2U; i + 1U < hw.txCaptured[0].size(); i += 2U)
    {
        serial.push_back(static_cast<char>(hw.txCaptured[0][i]));
    }
    EXPECT_EQ(serial.substr(0U, 5U), "EMBR-");
    EXPECT_EQ(serial.size(), 17U); // 5-char prefix + 12 hex UID digits
    hw.txCaptured[0].clear();

    // SET_ADDRESS(3).
    hw.pushSetup(
        &cdc, {0x00U, 0x05U, 0x03U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}
    );
    hw.drainEp0In(&cdc);
    EXPECT_EQ((hw.regs[kRegDcfg] >> 4U) & 0x7FU, 3U);

    // SET_CONFIGURATION(1).
    hw.pushSetup(
        &cdc, {0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}
    );
    hw.drainEp0In(&cdc);

    // Bulk OUT + read.
    hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{.ep = 1U, .pktSts = 2U, .bytes = {'H', 'i', '!'}}
    );
    hw.regs[kRegGintsts] |= kGintstsRxflvl;
    embrLiteDwc2CdcIrqHandler(&cdc);
    uint8_t outBytes[8]{};
    EXPECT_EQ(embrLiteDwc2CdcRead(&cdc, outBytes, sizeof(outBytes)), 3U);
    EXPECT_EQ(outBytes[0], 'H');
    EXPECT_EQ(outBytes[2], '!');

    // Bulk IN write.
    const std::array<uint8_t, 4> txPayload = {'O', 'K', '\r', '\n'};
    ASSERT_TRUE(embrLiteDwc2CdcWrite(&cdc, txPayload.data(), txPayload.size()));
    embrLiteDwc2CdcIrqHandler(&cdc);
    EXPECT_EQ(
        hw.txCaptured[1],
        (std::vector<uint8_t>{txPayload.begin(), txPayload.end()})
    );

    // Suspend blocks write; Resume restores write.
    hw.regs[kRegGintsts] |= kGintstsUsbsusp;
    embrLiteDwc2CdcIrqHandler(&cdc);
    EXPECT_FALSE(
        embrLiteDwc2CdcWrite(&cdc, txPayload.data(), txPayload.size())
    );
    hw.regs[kRegGintsts] |= kGintstsWkuint;
    embrLiteDwc2CdcIrqHandler(&cdc);
    ASSERT_TRUE(embrLiteDwc2CdcWrite(&cdc, txPayload.data(), txPayload.size()));

    // SET_LINE_CODING(1200) -> DTR=1 -> DTR=0 triggers 1200-baud touch.
    hw.pushSetup(&cdc, {0x21U, 0x20U, 0x00U, 0x00U, 0x00U, 0x00U, 7U, 0x00U});
    hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{
            .ep     = 0U,
            .pktSts = 2U,
            .bytes  = {0xB0U, 0x04U, 0x00U, 0x00U, 0x00U, 0x00U, 0x08U},
        }
    );
    hw.regs[kRegGintsts] |= kGintstsRxflvl;
    embrLiteDwc2CdcIrqHandler(&cdc);
    hw.regs[0xB08U]      |= kDoepintXfrc;
    hw.regs[kRegDaint]   |= (1UL << 16U);
    hw.regs[kRegGintsts] |= kGintstsOepint;
    embrLiteDwc2CdcIrqHandler(&cdc);
    hw.drainEp0In(&cdc);
    EXPECT_EQ(embrLiteDwc2CdcBaud(&cdc), 1200U);

    hw.pushSetup(
        &cdc, {0x21U, 0x22U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}
    );
    hw.drainEp0In(&cdc);
    EXPECT_TRUE(embrLiteDwc2CdcDtr(&cdc));
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(&cdc));

    hw.pushSetup(
        &cdc, {0x21U, 0x22U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}
    );
    hw.drainEp0In(&cdc);
    EXPECT_FALSE(embrLiteDwc2CdcDtr(&cdc));
    EXPECT_TRUE(embrLiteDwc2CdcTakeTouch(&cdc));
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(&cdc));

    embrLiteDwc2CdcStop(&cdc);
    EXPECT_NE(hw.regs[kRegDctl] & 0x2U, 0U);
}

namespace
{

constexpr uint32_t kRegGusbcfg  = 0x00CU;
constexpr uint32_t kRegDaintmsk = 0x81CU;
constexpr uint32_t kDepctlStall = 1UL << 21U;
constexpr uint32_t kDepctlOpen  = 1UL << 15U;
constexpr uint32_t kDepctlData0 = 1UL << 28U;
constexpr uint32_t kDepctlArmed = 1UL << 31U;

constexpr uint32_t
diepctl
(
    uint32_t ep
)
{
    return 0x900U + (0x20U * ep);
}

constexpr uint32_t
doepctl
(
    uint32_t ep
)
{
    return 0xB00U + (0x20U * ep);
}

constexpr embrLiteDwc2Config_t kConfig = {
    .baseAddr       = kFakeDwc2Base,
    .rxFifoWords    = 128U,
    .txFifoWords    = {16U, 64U, 16U, 0U},
    .bInternalPhy   = true,
    .bHighSpeedCore = false,
    .epCount        = 4U,
    .gccfgValue     = 0U,
    .trdt           = 0U,
};

/** @brief A product name of 31 characters: its descriptor fills a packet. */
constexpr const char *kLongName = "ABCDEFGHIJKLMNOPQRSTUVWXYZ01234";

/** @brief The CDC port on the fake core, as a host sees it. */
class LiteDwc2CdcTest : public ::testing::Test
{
  protected:
    FakeDwc2Hw             m_hw;
    embrLiteDwc2Cdc_t      m_cdc{};
    embrLiteDwc2Platform_t m_plat     = m_hw.platform();
    embrLiteDwc2Identity_t m_identity = {
        .vid           = 0x1209U,
        .pid           = 0x4D58U,
        .bcdDevice     = 0x0200U,
        .pManufacturer = "Embr",
        .pProduct      = kLongName,
        .pSerialPrefix = "EMBR-",
    };

    void interrupt(
        uint32_t flags
    )
    {
        m_hw.regs[kRegGintsts] |= flags;
        embrLiteDwc2CdcIrqHandler(&m_cdc);
    }

    void start()
    {
        ASSERT_TRUE(
            embrLiteDwc2CdcStart(&m_cdc, &kConfig, &m_identity, &m_plat)
        );
        interrupt(kGintstsUsbrst | kGintstsEnumdne);
    }

    void startConfigured()
    {
        start();
        request(0x00U, 0x09U, 1U, 0U);
    }

    void outComplete(
        uint32_t ep
    )
    {
        m_hw.regs[0xB08U + (0x20U * ep)] |= kDoepintXfrc;
        m_hw.regs[kRegDaint]             |= 1UL << (16U + ep);
        interrupt(kGintstsOepint);
    }

    /** @brief The host sends @p bytes to @p ep. */
    void hostSends(
        uint8_t                     ep,
        const std::vector<uint8_t> &bytes
    )
    {
        m_hw.regs[doepctl(ep)] &= ~kDepctlArmed;
        m_hw.rxQueue.push_back(
            FakeDwc2Hw::RxItem{.ep = ep, .pktSts = 2U, .bytes = bytes}
        );
        interrupt(kGintstsRxflvl);
        outComplete(ep);
    }

    /** @brief A control request and its answer; the packets' sizes are in
     *         `hw.txSizes[0]`. */
    std::vector<uint8_t> request(
        uint8_t  type,
        uint8_t  code,
        uint16_t value,
        uint16_t length
    )
    {
        m_hw.txCaptured[0].clear();
        m_hw.txSizes[0].clear();
        m_hw.regs[diepctl(0U)] &= ~kDepctlStall;
        m_hw.regs[doepctl(0U)] &= ~kDepctlStall;
        m_hw.pushSetup(
            &m_cdc, {
                        type,
                        code,
                        static_cast<uint8_t>(value),
                        static_cast<uint8_t>(value >> 8U),
                        0U,
                        0U,
                        static_cast<uint8_t>(length),
                        static_cast<uint8_t>(length >> 8U),
                    }
        );
        for (int i = 0; i < 4; ++i)
        {
            embrLiteDwc2CdcIrqHandler(&m_cdc);
        }
        if (m_cdc.ep0State == EMBR_LITE_DWC2_EP0_STATUS_OUT)
        {
            outComplete(0U);
        }
        EXPECT_EQ(m_cdc.ep0State, EMBR_LITE_DWC2_EP0_IDLE);
        return m_hw.txCaptured[0];
    }

    bool stalled()
    {
        return (m_hw.regs[diepctl(0U)] & kDepctlStall) != 0U &&
               (m_hw.regs[doepctl(0U)] & kDepctlStall) != 0U;
    }

    /** @brief A string descriptor's text. */
    std::string text(
        uint8_t index
    )
    {
        const auto answer =
            request(0x80U, 0x06U, static_cast<uint16_t>(0x0300U | index), 255U);
        std::string out;
        for (size_t i = 2U; i + 1U < answer.size(); i += 2U)
        {
            out.push_back(static_cast<char>(answer[i]));
        }
        return out;
    }
};

using Sizes = std::vector<uint32_t>;
using Bytes = std::vector<uint8_t>;

} // namespace

TEST_F(
    LiteDwc2CdcTest,
    AnswersTheStandardRequests
)
{
    start();
    EXPECT_EQ(request(0x80U, 0x08U, 0U, 1U), (Bytes{0U})) << "unconfigured";
    request(0x00U, 0x09U, 1U, 0U);
    EXPECT_EQ(request(0x80U, 0x08U, 0U, 1U), (Bytes{1U})) << "configured";
    EXPECT_EQ(request(0x80U, 0x00U, 0U, 2U), (Bytes{0U, 0U})) << "status";
    EXPECT_EQ(request(0x81U, 0x0AU, 0U, 1U), (Bytes{0U})) << "interface";

    // The configuration descriptor takes two packets, or what was asked for.
    const auto config = request(0x80U, 0x06U, 0x0200U, 255U);
    ASSERT_EQ(config.size(), 67U);
    EXPECT_EQ(config[2], 67U);
    EXPECT_EQ(m_hw.txSizes[0], (Sizes{64U, 3U}));
    EXPECT_EQ(
        request(0x80U, 0x06U, 0x0200U, 9U),
        (Bytes{config.begin(), config.begin() + 9})
    );
    EXPECT_FALSE(stalled());

    EXPECT_EQ(request(0x80U, 0x06U, 0x0600U, 10U), Bytes{});
    EXPECT_TRUE(stalled()) << "a descriptor it doesn't have";
    EXPECT_EQ(request(0x80U, 0x06U, 0x0304U, 255U), Bytes{});
    EXPECT_TRUE(stalled()) << "a string it doesn't have";
    EXPECT_EQ(request(0xC0U, 0x01U, 0U, 4U), Bytes{});
    EXPECT_TRUE(stalled()) << "a vendor's request";

    // Without a configuration nothing can be sent.
    const uint8_t byte = 1U;
    request(0x00U, 0x09U, 0U, 0U);
    EXPECT_FALSE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
}

TEST_F(
    LiteDwc2CdcTest,
    AnswersTheClassRequests
)
{
    startConfigured();
    EXPECT_EQ(
        request(0xA1U, 0x21U, 0U, 7U), (Bytes{0U, 0xC2U, 1U, 0U, 0U, 0U, 8U})
    );
    EXPECT_EQ(embrLiteDwc2CdcBaud(&m_cdc), 115200U);
    request(0x21U, 0x23U, 0U, 0U);
    EXPECT_EQ(m_hw.txSizes[0], (Sizes{0U})) << "a break is acknowledged";

    // At any rate but 1200 baud, dropping DTR isn't the touch.
    request(0x21U, 0x22U, 1U, 0U);
    request(0x21U, 0x22U, 0U, 0U);
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(&m_cdc));
}

TEST_F(
    LiteDwc2CdcTest,
    NamesItself
)
{
    start();
    EXPECT_EQ(
        request(0x80U, 0x06U, 0x0300U, 255U), (Bytes{4U, 3U, 0x09U, 0x04U})
    );
    EXPECT_EQ(text(1U), "Embr");
    EXPECT_EQ(text(2U), kLongName);
    EXPECT_EQ(m_hw.txSizes[0], (Sizes{64U, 0U}))
        << "a full last packet needs an empty one after it";

    // Longer names are cut; so is a prefix, never the chip's digits.
    const std::string longer = std::string(kLongName) + "56789";
    m_identity.pManufacturer = nullptr;
    m_identity.pProduct      = longer.c_str();
    m_identity.pSerialPrefix = longer.c_str();
    start();
    EXPECT_EQ(text(1U), "");
    EXPECT_EQ(text(2U), kLongName);
    const std::string cut = text(3U);
    EXPECT_EQ(cut.size(), 31U);
    EXPECT_EQ(cut.substr(0U, 19U), longer.substr(0U, 19U));

    m_identity.pSerialPrefix = nullptr;
    start();
    EXPECT_EQ(text(3U), cut.substr(19U));
    m_plat.getUid = nullptr;
    start();
    EXPECT_EQ(text(3U), "000000000000");
}

TEST_F(
    LiteDwc2CdcTest,
    WritesInPackets
)
{
    startConfigured();
    m_hw.pInterrupted = &m_cdc;
    Bytes data(130U);
    for (size_t i = 0U; i < data.size(); ++i)
    {
        data[i] = static_cast<uint8_t>(i);
    }
    ASSERT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, data.data(), 130U));
    EXPECT_EQ(m_hw.txSizes[1], (Sizes{64U, 64U, 2U}));
    EXPECT_EQ(m_hw.txCaptured[1], data);

    m_hw.txSizes[1].clear();
    ASSERT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, data.data(), 128U));
    EXPECT_EQ(m_hw.txSizes[1], (Sizes{64U, 64U, 0U}));
}

TEST_F(
    LiteDwc2CdcTest,
    AWriteGivesUpWhenTheHostDoesNotRead
)
{
    startConfigured();
    const uint8_t byte = 1U;
    ASSERT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    const uint32_t before = m_hw.nowTick;
    EXPECT_FALSE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    EXPECT_GE(m_hw.nowTick - before, 50U);
    EXPECT_EQ(m_hw.txSizes[1], (Sizes{1U}));

    // Without a clock it can't wait.
    m_plat.nowMs = nullptr;
    startConfigured();
    m_hw.txSizes[1].clear();
    EXPECT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    EXPECT_FALSE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    EXPECT_EQ(m_hw.txSizes[1], (Sizes{1U}));
}

TEST_F(
    LiteDwc2CdcTest,
    HoldsTheHostBackUntilThereIsRoom
)
{
    startConfigured();
    uint8_t                  next = 0U;
    std::vector<uint8_t>     sent;
    std::vector<uint8_t>     received;
    std::array<uint8_t, 600> buffer{};
    // Twice, so that the ring wraps.
    for (int round = 0; round < 2; ++round)
    {
        int packets = 0;
        while ((m_hw.regs[doepctl(1U)] & kDepctlArmed) != 0U && packets < 20)
        {
            Bytes packet(64U);
            for (auto &b : packet)
            {
                b = next++;
            }
            next = static_cast<uint8_t>(next + 7U);
            sent.insert(sent.end(), packet.begin(), packet.end());
            hostSends(1U, packet);
            ++packets;
        }
        EXPECT_EQ(packets, 7) << "the ring holds 511 bytes";

        // One byte makes room for a whole packet again.
        ASSERT_EQ(embrLiteDwc2CdcRead(&m_cdc, buffer.data(), 1U), 1U);
        received.push_back(buffer[0]);
        EXPECT_NE(m_hw.regs[doepctl(1U)] & kDepctlArmed, 0U);
        EXPECT_TRUE(m_hw.bIrqState);
        const size_t n =
            embrLiteDwc2CdcRead(&m_cdc, buffer.data(), buffer.size());
        received.insert(received.end(), buffer.begin(), buffer.begin() + n);
    }
    EXPECT_EQ(received, sent);

    // After a bus reset there is nothing to receive until it's configured.
    while ((m_hw.regs[doepctl(1U)] & kDepctlArmed) != 0U)
    {
        hostSends(1U, Bytes(64U));
    }
    interrupt(kGintstsUsbrst);
    (void)embrLiteDwc2CdcRead(&m_cdc, buffer.data(), buffer.size());
    EXPECT_EQ(m_hw.regs[doepctl(1U)] & kDepctlArmed, 0U);
}

TEST_F(
    LiteDwc2CdcTest,
    DropsWhatDoesNotBelongToIt
)
{
    startConfigured();
    std::array<uint8_t, 100> buffer{};
    hostSends(3U, {1U, 2U, 3U, 4U, 5U});
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, buffer.data(), buffer.size()), 0U);
    EXPECT_TRUE(m_hw.currentRxWords.empty()) << "read out of the FIFO";

    // No full-speed packet is longer than 64 bytes: the rest is dropped.
    hostSends(1U, Bytes(70U, 9U));
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, buffer.data(), buffer.size()), 64U);
    EXPECT_TRUE(m_hw.currentRxWords.empty());
}

TEST_F(
    LiteDwc2CdcTest,
    AStoppedPortStaysQuiet
)
{
    startConfigured();
    request(0x21U, 0x22U, 1U, 0U);
    ASSERT_TRUE(embrLiteDwc2CdcDtr(&m_cdc));
    ASSERT_TRUE(m_hw.bIrqState);
    while ((m_hw.regs[doepctl(1U)] & kDepctlArmed) != 0U)
    {
        hostSends(1U, Bytes(64U, 5U));
    }
    embrLiteDwc2CdcStop(&m_cdc);
    EXPECT_FALSE(m_hw.bIrqState);
    EXPECT_FALSE(embrLiteDwc2CdcDtr(&m_cdc));

    const uint8_t byte = 1U;
    EXPECT_FALSE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    EXPECT_TRUE(m_hw.txSizes[1].empty());
    EXPECT_FALSE(m_hw.bIrqState) << "a write turned the interrupt back on";
    m_hw.bIrqState = false;
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(&m_cdc));
    EXPECT_FALSE(m_hw.bIrqState) << "a touch turned the interrupt back on";
    m_hw.bIrqState = false;
    std::array<uint8_t, 600> buffer{};
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, buffer.data(), buffer.size()), 448U)
        << "what had arrived can still be read";
    EXPECT_FALSE(m_hw.bIrqState) << "a read turned the interrupt back on";
    EXPECT_EQ(m_hw.regs[doepctl(1U)] & kDepctlArmed, 0U);

    // Neither a late interrupt nor a second stop does anything.
    m_hw.regs[kRegDctl] = 0U;
    interrupt(kGintstsUsbrst);
    EXPECT_NE(m_hw.regs[kRegGintsts] & kGintstsUsbrst, 0U);
    embrLiteDwc2CdcStop(&m_cdc);
    EXPECT_EQ(m_hw.regs[kRegDctl], 0U);

    m_hw.pInterrupted = &m_cdc;
    startConfigured();
    EXPECT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U)) << "it starts again";
}

TEST_F(
    LiteDwc2CdcTest,
    WorksWithoutTheOptionalHooks
)
{
    m_plat.irqEnable = nullptr;
    m_plat.delayMs   = nullptr;
    startConfigured();
    hostSends(1U, {7U});
    uint8_t byte = 0U;
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, &byte, 1U), 1U);
    EXPECT_EQ(byte, 7U);
    EXPECT_TRUE(embrLiteDwc2CdcWrite(&m_cdc, &byte, 1U));
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(&m_cdc));
    embrLiteDwc2CdcStop(&m_cdc);
    EXPECT_FALSE(m_hw.bIrqState);
}

TEST_F(
    LiteDwc2CdcTest,
    DoesNotStartOnACoreThatHangs
)
{
    m_hw.grstctlStuck = kGrstctlCsrst;
    EXPECT_FALSE(embrLiteDwc2CdcStart(&m_cdc, &kConfig, &m_identity, &m_plat));
    EXPECT_FALSE(m_hw.bIrqState);
    m_hw.grstctlStuck      = 0U;
    m_hw.regs[kRegGrstctl] = 0U; // never idle
    EXPECT_FALSE(embrLiteDwc2CdcStart(&m_cdc, &kConfig, &m_identity, &m_plat));
    EXPECT_FALSE(m_hw.bIrqState);
}

TEST_F(
    LiteDwc2CdcTest,
    RefusesMissingArguments
)
{
    auto noCore     = kConfig;
    noCore.baseAddr = 0U;
    EXPECT_FALSE(embrLiteDwc2CdcStart(nullptr, &kConfig, &m_identity, &m_plat));
    EXPECT_FALSE(embrLiteDwc2CdcStart(&m_cdc, nullptr, &m_identity, &m_plat));
    EXPECT_FALSE(embrLiteDwc2CdcStart(&m_cdc, &kConfig, nullptr, &m_plat));
    EXPECT_FALSE(embrLiteDwc2CdcStart(&m_cdc, &noCore, &m_identity, &m_plat));

    uint8_t byte = 0U;
    embrLiteDwc2CdcIrqHandler(nullptr);
    embrLiteDwc2CdcStop(nullptr);
    EXPECT_EQ(embrLiteDwc2CdcRead(nullptr, &byte, 1U), 0U);
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, nullptr, 1U), 0U);
    EXPECT_EQ(embrLiteDwc2CdcRead(&m_cdc, &byte, 0U), 0U);
    EXPECT_FALSE(embrLiteDwc2CdcWrite(nullptr, &byte, 1U));
    EXPECT_EQ(embrLiteDwc2CdcBaud(nullptr), 0U);
    EXPECT_FALSE(embrLiteDwc2CdcDtr(nullptr));
    EXPECT_FALSE(embrLiteDwc2CdcTakeTouch(nullptr));
}

TEST_F(
    LiteDwc2CdcTest,
    SetsTheCoreUpForItsPhy
)
{
    auto cfg             = kConfig;
    m_hw.regs[kRegGccfg] = 0x55U;
    ASSERT_TRUE(embrLiteDwc2CdcStart(&m_cdc, &cfg, &m_identity, &m_plat));
    EXPECT_EQ(m_hw.regs[kRegGccfg], 0x55U) << "0 leaves it alone";
    EXPECT_EQ((m_hw.regs[kRegGusbcfg] >> 10U) & 0xFU, 6U) << "the default";
    EXPECT_NE(m_hw.regs[kRegGusbcfg] & (1UL << 6U), 0U) << "the internal PHY";
    EXPECT_EQ(m_hw.regs[kRegDcfg] & 3U, 3U);

    m_hw.regs.clear();
    m_hw.regs[kRegGrstctl] = kGrstctlAhbidl;
    cfg.bInternalPhy       = false;
    cfg.bHighSpeedCore     = true;
    cfg.trdt               = 9U;
    cfg.epCount            = 0U; // as if 4
    ASSERT_TRUE(embrLiteDwc2CdcStart(&m_cdc, &cfg, &m_identity, &m_plat));
    EXPECT_EQ((m_hw.regs[kRegGusbcfg] >> 10U) & 0xFU, 9U);
    EXPECT_EQ(m_hw.regs[kRegGusbcfg] & (1UL << 6U), 0U);
    EXPECT_EQ(m_hw.regs[kRegDcfg] & 3U, 1U) << "full speed on a fast PHY";
    m_hw.regs[diepctl(3U)] = kDepctlStall;
    interrupt(kGintstsUsbrst);
    EXPECT_EQ(m_hw.regs[diepctl(3U)], 0U);

    cfg.bHighSpeedCore = false;
    ASSERT_TRUE(embrLiteDwc2CdcStart(&m_cdc, &cfg, &m_identity, &m_plat));
    EXPECT_EQ(m_hw.regs[kRegDcfg] & 3U, 3U);
}

namespace
{

/** @brief The endpoint driver on the fake core. */
class LiteDwc2PcdTest : public ::testing::Test
{
  protected:
    FakeDwc2Hw               m_hw;
    PcdEvents                m_ev;
    embrHalUsbPcdCallbacks_t m_cbs    = PcdEvents::callbacks();
    embrLiteDwc2Platform_t   m_plat   = m_hw.platform();
    embrHalUsbPcdConfig_t    m_pcdCfg = {
        .usb        = EMBR_HAL_USB_OTG_FS,
        .pinDm      = {},
        .pinDp      = {},
        .irqPrio    = 6U,
        .pCallbacks = &m_cbs,
        .pCbCtx     = &m_ev,
    };
    embrHalUsbPcdObj_t m_obj{};

    void start()
    {
        ASSERT_TRUE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, &kConfig, &m_plat));
        ASSERT_TRUE(m_obj.iface.pOps->start(m_obj.iface.pCtx));
        interrupt(kGintstsUsbrst | kGintstsEnumdne);
    }

    void interrupt(
        uint32_t flags
    )
    {
        m_hw.regs[kRegGintsts] |= flags;
        embrLiteDwc2PcdIrqHandler(&m_obj);
    }
};

} // namespace

TEST_F(
    LiteDwc2PcdTest,
    OpensStallsAndClosesEndpoints
)
{
    start();
    const auto &ops  = *m_obj.iface.pOps;
    void       *pCtx = m_obj.iface.pCtx;
    const auto  reg  = [this](uint32_t offset) -> uint32_t &
    {
        return m_hw.regs[offset];
    };
    for (const bool bIn : {true, false})
    {
        const auto     addr = static_cast<uint8_t>(bIn ? 0x82U : 0x02U);
        const uint32_t ctl  = bIn ? diepctl(2U) : doepctl(2U);
        const uint32_t both = (1UL << 2U) | (1UL << 18U);
        const uint32_t mask = bIn ? (1UL << 2U) : (1UL << 18U);
        ops.epOpen(pCtx, addr, 32U, EMBR_HAL_USB_EP_TYPE_INTR);
        EXPECT_NE(reg(ctl) & kDepctlOpen, 0U);
        EXPECT_EQ(reg(ctl) & 0x7FFU, 32U);
        EXPECT_EQ(reg(kRegDaintmsk) & both, mask);

        ops.epSetStall(pCtx, addr);
        EXPECT_NE(reg(ctl) & kDepctlStall, 0U);
        EXPECT_EQ(reg(bIn ? doepctl(2U) : diepctl(2U)) & kDepctlStall, 0U);
        reg(ctl) &= ~kDepctlData0;
        ops.epClrStall(pCtx, addr);
        EXPECT_EQ(reg(ctl) & kDepctlStall, 0U);
        EXPECT_NE(reg(ctl) & kDepctlData0, 0U) << "its data starts over";

        ops.epClose(pCtx, addr);
        EXPECT_EQ(reg(ctl) & kDepctlOpen, 0U);
        EXPECT_EQ(reg(kRegDaintmsk) & both, 0U);
    }

    // A stall of the control endpoint is for both directions.
    ops.epSetStall(pCtx, 0U);
    EXPECT_NE(reg(diepctl(0U)) & kDepctlStall, 0U);
    EXPECT_NE(reg(doepctl(0U)) & kDepctlStall, 0U);

    // A flush asks for one endpoint's FIFO, or for the receive FIFO.
    m_hw.grstctlStuck = kGrstctlTxfflsh | kGrstctlRxfflsh;
    ops.epFlush(pCtx, 0x82U);
    EXPECT_EQ(
        reg(kRegGrstctl) & ~kGrstctlAhbidl, kGrstctlTxfflsh | (2UL << 6U)
    );
    ops.epFlush(pCtx, 0x02U);
    EXPECT_EQ(reg(kRegGrstctl) & ~kGrstctlAhbidl, kGrstctlRxfflsh);
}

TEST_F(
    LiteDwc2PcdTest,
    ControlTransfers
)
{
    start();
    const auto &ops   = *m_obj.iface.pOps;
    void       *pCtx  = m_obj.iface.pCtx;
    const Bytes setup = {0x80U, 6U, 0U, 1U, 0U, 0U, 18U, 0U};
    m_hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{.ep = 0U, .pktSts = 6U, .bytes = setup}
    );
    interrupt(kGintstsRxflvl);
    m_hw.regs[0xB08U]    |= kDoepintStup;
    m_hw.regs[kRegDaint] |= 1UL << 16U;
    interrupt(kGintstsOepint);
    EXPECT_EQ(m_ev.setupPkt, setup);
    EXPECT_TRUE(m_ev.dataOutEps.empty());

    // 64 bytes unless told otherwise; an empty packet is a whole transfer.
    ASSERT_TRUE(ops.epReceive(pCtx, 0U, nullptr, 0U));
    EXPECT_EQ(m_hw.regs[0xB10U] & 0x7FU, 64U);
    ASSERT_TRUE(ops.epTransmit(pCtx, 0x80U, nullptr, 0U));
    interrupt(kGintstsIepint);
    EXPECT_EQ(m_ev.dataInEps, (Bytes{0U}));

    // What doesn't fit the buffer is read and dropped.
    Bytes buffer(8U, 0xEEU);
    ASSERT_TRUE(ops.epReceive(pCtx, 0U, buffer.data(), 6U));
    EXPECT_EQ(m_hw.regs[0xB10U] & 0x7FU, 6U);
    m_hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{.ep = 0U, .pktSts = 2U, .bytes = Bytes(9U, 1U)}
    );
    interrupt(kGintstsRxflvl);
    EXPECT_EQ(buffer, (Bytes{1U, 1U, 1U, 1U, 1U, 1U, 0xEEU, 0xEEU}));
    EXPECT_TRUE(m_hw.currentRxWords.empty());

    // So is a packet for an endpoint that isn't there.
    m_hw.rxQueue.push_back(
        FakeDwc2Hw::RxItem{.ep = 9U, .pktSts = 2U, .bytes = Bytes(5U, 2U)}
    );
    interrupt(kGintstsRxflvl);
    EXPECT_TRUE(m_hw.currentRxWords.empty());
}

TEST_F(
    LiteDwc2PcdTest,
    WorksWithoutCallbacks
)
{
    const embrHalUsbPcdCallbacks_t none{};
    for (const auto *pCallbacks :
         {&none, static_cast<decltype(&none)>(nullptr)})
    {
        m_pcdCfg.pCallbacks = pCallbacks;
        start();
        m_hw.regs[0x908U]    |= kDiepintXfrc;
        m_hw.regs[0xB08U]    |= kDoepintXfrc | kDoepintStup;
        m_hw.regs[kRegDaint] |= (1UL << 16U) | 1UL;
        interrupt(
            kGintstsOepint | kGintstsIepint | kGintstsUsbsusp | kGintstsWkuint
        );
        EXPECT_EQ(m_hw.regs[0x908U] | m_hw.regs[0xB08U], 0U) << "acknowledged";
        EXPECT_EQ(
            m_hw.regs[kRegGintsts] & (kGintstsUsbsusp | kGintstsWkuint), 0U
        );
    }
}

TEST_F(
    LiteDwc2PcdTest,
    KnowsItsCoreAndChip
)
{
    ASSERT_TRUE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, &kConfig, &m_plat));
    const auto &ops  = *m_obj.iface.pOps;
    void       *pCtx = m_obj.iface.pCtx;
    for (const auto &[id, bPresent] : {
             std::pair{0U, false},
             std::pair{0x1200U, true},
             std::pair{0x4F54281AU, true},
             std::pair{0xFFFFFFFFU, false},
         })
    {
        m_hw.regs[kRegCid] = id;
        EXPECT_EQ(ops.isHwPresent(pCtx), bPresent) << std::hex << id;
    }

    std::array<uint32_t, 3> uid = {1U, 2U, 3U};
    ops.getDeviceUid(pCtx, uid.data());
    EXPECT_EQ(uid[0], m_hw.uid[0]);
    EXPECT_EQ(uid[2], m_hw.uid[2]);
    m_plat.getUid = nullptr;
    ASSERT_TRUE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, &kConfig, &m_plat));
    ops.getDeviceUid(pCtx, uid.data());
    EXPECT_EQ(uid, (std::array<uint32_t, 3>{}));
    ops.getDeviceUid(pCtx, nullptr);

    // Before it starts an interrupt does nothing, nor if the core hangs.
    interrupt(kGintstsUsbrst);
    EXPECT_EQ(m_ev.resets, 0);
    m_hw.grstctlStuck = kGrstctlCsrst;
    EXPECT_FALSE(ops.start(pCtx));
    EXPECT_FALSE(m_hw.bIrqState);
    interrupt(kGintstsUsbrst);
    EXPECT_EQ(m_ev.resets, 0);
}

TEST_F(
    LiteDwc2PcdTest,
    RefusesMissingArgumentsAndEndpoints
)
{
    auto noCore     = kConfig;
    noCore.baseAddr = 0U;
    EXPECT_FALSE(embrLiteDwc2PcdInit(nullptr, &m_pcdCfg, &kConfig, &m_plat));
    EXPECT_FALSE(embrLiteDwc2PcdInit(&m_obj, nullptr, &kConfig, &m_plat));
    EXPECT_FALSE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, nullptr, &m_plat));
    EXPECT_FALSE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, &noCore, &m_plat));
    embrLiteDwc2PcdIrqHandler(nullptr);
    embrLiteDwc2PcdIrqHandler(&m_obj); // never initialized

    start();
    const auto &ops = *m_obj.iface.pOps;
    EXPECT_FALSE(ops.isHwPresent(nullptr));
    EXPECT_FALSE(ops.start(nullptr));
    ops.setAddress(nullptr, 1U);
    ops.epFlush(nullptr, 0x81U);
    const auto before = m_hw.regs;
    uint8_t    byte   = 0U;
    // No such device, and no such endpoint.
    for (const auto &[pCtx, ep] :
         {std::pair<void *, uint8_t>{nullptr, 1U}, {m_obj.iface.pCtx, 8U}})
    {
        ops.epOpen(pCtx, ep, 64U, EMBR_HAL_USB_EP_TYPE_BULK);
        ops.epClose(pCtx, ep);
        ops.epSetStall(pCtx, ep);
        ops.epClrStall(pCtx, ep);
        EXPECT_FALSE(ops.epTransmit(pCtx, ep, &byte, 1U));
        EXPECT_FALSE(ops.epReceive(pCtx, ep, &byte, 1U));
        EXPECT_EQ(ops.epGetRxCount(pCtx, ep), 0U);
    }
    EXPECT_EQ(m_hw.regs, before);
}

TEST_F(
    LiteDwc2PcdTest,
    UsesTheRegistersThemselvesWithoutHooks
)
{
    std::array<uint32_t, 0x240> core{};
    auto                        cfg = kConfig;
    cfg.baseAddr                    = reinterpret_cast<uintptr_t>(core.data());
    core[kRegCid / 4U]              = 0x4F54281AU;
    ASSERT_TRUE(embrLiteDwc2PcdInit(&m_obj, &m_pcdCfg, &cfg, nullptr));
    EXPECT_TRUE(m_obj.iface.pOps->isHwPresent(m_obj.iface.pCtx));
    m_obj.iface.pOps->setAddress(m_obj.iface.pCtx, 5U);
    EXPECT_EQ(core[kRegDcfg / 4U], 5UL << 4U);
}
