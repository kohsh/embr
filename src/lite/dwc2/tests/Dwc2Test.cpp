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
#include <unordered_map>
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
        return fromCtx(pCtx).nowTick++;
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
                kGrstctlAhbidl;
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
                if (hw.txPendingSize[ep] == 0U)
                {
                    hw.txCaptured[ep].clear();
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
