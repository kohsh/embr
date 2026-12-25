/**
 * @file f15_lite_usb.cpp
 * @brief F-15 fuzzer: `embr::lite_dwc2` PCD and CDC IRQ handlers against
 *        fuzzed register reads and structured DWC2 register simulation.
 */

/* ==== Library Includes ==================================================== */
#include <embr/lite/dwc2/dwc2.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <vector>

namespace
{

constexpr uintptr_t kFakeDwc2Base  = 0x50000000U;
constexpr uint32_t  kRegGrstctl    = 0x010U;
constexpr uint32_t  kRegGintsts    = 0x014U;
constexpr uint32_t  kRegGrxstsp    = 0x020U;
constexpr uint32_t  kRegCid        = 0x03CU;
constexpr uint32_t  kRegDaint      = 0x818U;
constexpr uint32_t  kGrstctlCsrst  = 1UL << 0U;
constexpr uint32_t  kGrstctlRxflsh = 1UL << 4U;
constexpr uint32_t  kGrstctlTxflsh = 1UL << 5U;
constexpr uint32_t  kGrstctlAhbidl = 1UL << 31U;
constexpr uint32_t  kGintstsRxflvl = 1UL << 4U;
constexpr uint32_t  kGintstsUsbrst = 1UL << 12U;
constexpr uint32_t  kGintstsEnum   = 1UL << 13U;
constexpr uint32_t  kGintstsIep    = 1UL << 18U;
constexpr uint32_t  kGintstsOep    = 1UL << 19U;
constexpr uint32_t  kDiepintXfrc   = 1UL << 0U;
constexpr uint32_t  kDoepintXfrc   = 1UL << 0U;
constexpr uint32_t  kDoepintStup   = 1UL << 3U;

constexpr size_t  kMaxRegReadsPerCall = 1000000U;
constexpr size_t  kCanaryMargin       = 16U;
constexpr uint8_t kCanaryByte         = 0xA5U;
constexpr size_t  kRxBufCapacity      = 64U;

struct HostileRegCtx
{
    std::vector<uint32_t> stream;
    size_t                pos      = 0U;
    size_t                reads    = 0U;
    uint32_t              nowTick  = 1U;
    size_t                nowCalls = 0U;

    static uint32_t regRead(
        void     *pCtx,
        uintptr_t addr
    )
    {
        auto &ctx = *static_cast<HostileRegCtx *>(pCtx);
        if (++ctx.reads > kMaxRegReadsPerCall)
        {
            std::abort();
        }
        const auto off = static_cast<uint32_t>(addr - kFakeDwc2Base);
        if (ctx.pos < ctx.stream.size())
        {
            return ctx.stream[ctx.pos++];
        }
        if (off == kRegGrstctl)
        {
            return kGrstctlAhbidl;
        }
        return 0U;
    }

    static void regWrite(
        void * /*pCtx*/,
        uintptr_t /*addr*/,
        uint32_t /*value*/
    )
    {
    }

    static uint32_t nowMs(
        void *pCtx
    )
    {
        auto &ctx = *static_cast<HostileRegCtx *>(pCtx);
        if (++ctx.nowCalls > 10000U)
        {
            std::abort();
        }
        return ctx.nowTick++;
    }

    static void delayMs(
        void    *pCtx,
        uint32_t ms
    )
    {
        static_cast<HostileRegCtx *>(pCtx)->nowTick += ms;
    }

    static void irqEnable(
        void * /*pCtx*/,
        bool /*bEnable*/
    )
    {
    }

    static void getUid(
        void * /*pCtx*/,
        uint32_t uidOut[3]
    )
    {
        uidOut[0] = 0x11223344U;
        uidOut[1] = 0x55667788U;
        uidOut[2] = 0x99AABBCCU;
    }

    embrLiteDwc2Platform_t platform()
    {
        return {
            .pCtx      = this,
            .nowMs     = &HostileRegCtx::nowMs,
            .delayMs   = &HostileRegCtx::delayMs,
            .irqEnable = &HostileRegCtx::irqEnable,
            .getUid    = &HostileRegCtx::getUid,
            .regRead   = &HostileRegCtx::regRead,
            .regWrite  = &HostileRegCtx::regWrite,
        };
    }
};

void
nopReset
(
    void * /*pCtx*/
)
{
}

void
nopSuspend
(
    void * /*pCtx*/
)
{
}

void
nopResume
(
    void * /*pCtx*/
)
{
}

void
nopSetup
(
    void * /*pCtx*/,
    const uint8_t /*setup*/[8]
)
{
}

void
nopEp
(
    void * /*pCtx*/,
    uint8_t /*epNum*/
)
{
}

void
testHostileRegStream
(
    FuzzedDataProvider &fdp
)
{
    HostileRegCtx ctx;
    const auto    nWords = fdp.ConsumeIntegralInRange<size_t>(0U, 128U);
    ctx.stream.reserve(nWords);
    for (size_t i = 0U; i < nWords; ++i)
    {
        ctx.stream.push_back(fdp.ConsumeIntegral<uint32_t>());
    }
    const auto plat = ctx.platform();

    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = kFakeDwc2Base,
        .rxFifoWords    = 128U,
        .txFifoWords    = {16U, 64U, 16U, 0U},
        .bInternalPhy   = true,
        .bHighSpeedCore = false,
        .epCount        = 4U,
        .gccfgValue     = 0U,
        .trdt           = 6U,
    };

    // 1. PCD mode with canary-guarded OUT buffers.
    {
        static const embrHalUsbPcdCallbacks_t kCbs = {
            .onReset      = &nopReset,
            .onDisconnect = nullptr,
            .onSuspend    = &nopSuspend,
            .onResume     = &nopResume,
            .onSetup      = &nopSetup,
            .onDataIn     = &nopEp,
            .onDataOut    = &nopEp,
        };
        const embrHalUsbPcdConfig_t pcdCfg = {
            .usb        = EMBR_HAL_USB_OTG_FS,
            .pinDm      = {},
            .pinDp      = {},
            .irqPrio    = 6U,
            .pCallbacks = &kCbs,
            .pCbCtx     = nullptr,
        };

        embrHalUsbPcdObj_t obj{};
        if (!embrLiteDwc2PcdInit(&obj, &pcdCfg, &dwcCfg, &plat))
        {
            std::abort();
        }
        ctx.reads = 0U;
        (void)obj.iface.pOps->start(obj.iface.pCtx);

        std::array<std::vector<uint8_t>, 4> outBufs;
        for (uint8_t ep = 0U; ep < 4U; ++ep)
        {
            outBufs[ep].assign(
                kRxBufCapacity + (2U * kCanaryMargin), kCanaryByte
            );
            const auto armCap = fdp.ConsumeIntegralInRange<uint32_t>(
                0U, static_cast<uint32_t>(kRxBufCapacity)
            );
            (void)obj.iface.pOps->epReceive(
                obj.iface.pCtx, ep, outBufs[ep].data() + kCanaryMargin, armCap
            );
        }

        const size_t savedPos = ctx.pos;
        for (int round = 0; round < 6; ++round)
        {
            ctx.reads = 0U;
            embrLiteDwc2PcdIrqHandler(&obj);
            for (const auto &buf : outBufs)
            {
                for (size_t i = 0U; i < kCanaryMargin; ++i)
                {
                    if ((buf[i] != kCanaryByte) ||
                        (buf[buf.size() - 1U - i] != kCanaryByte))
                    {
                        std::abort();
                    }
                }
            }
        }
        ctx.pos = savedPos;
    }

    // 2. CDC mode under hostile register reads.
    {
        const embrLiteDwc2Identity_t id = {
            .vid           = 0x1209U,
            .pid           = 0x4D58U,
            .bcdDevice     = 0x0200U,
            .pManufacturer = "Embr",
            .pProduct      = "Embr CDC",
            .pSerialPrefix = "FZZ-",
        };
        embrLiteDwc2Cdc_t cdc{};
        ctx.reads = 0U;
        if (embrLiteDwc2CdcStart(&cdc, &dwcCfg, &id, &plat))
        {
            for (int round = 0; round < 6; ++round)
            {
                ctx.reads = 0U;
                embrLiteDwc2CdcIrqHandler(&cdc);
                if ((cdc.rxHead >= EMBR_LITE_DWC2_CDC_RX_RING) ||
                    (cdc.rxTail >= EMBR_LITE_DWC2_CDC_RX_RING))
                {
                    std::abort();
                }
            }
            std::array<uint8_t, 64> tmp{};
            (void)embrLiteDwc2CdcRead(&cdc, tmp.data(), tmp.size());
            ctx.nowCalls = 0U;
            (void)embrLiteDwc2CdcWrite(&cdc, tmp.data(), 4U);
            ctx.reads = 0U;
            embrLiteDwc2CdcStop(&cdc);
        }
    }
}

struct SimDwc2Hw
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
    size_t                                 reads   = 0U;

    SimDwc2Hw()
    {
        regs[kRegCid]     = 0x00001200U;
        regs[kRegGrstctl] = kGrstctlAhbidl;
    }

    static uint32_t regRead(
        void     *pCtx,
        uintptr_t addr
    )
    {
        auto &hw = *static_cast<SimDwc2Hw *>(pCtx);
        if (++hw.reads > kMaxRegReadsPerCall)
        {
            std::abort();
        }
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
        auto      &hw  = *static_cast<SimDwc2Hw *>(pCtx);
        const auto off = static_cast<uint32_t>(addr - kFakeDwc2Base);
        if (off == kRegGrstctl)
        {
            hw.regs[off] =
                (value & ~(kGrstctlCsrst | kGrstctlTxflsh | kGrstctlRxflsh)) |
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
                    hw.regs[0x908U + (0x20U * ep)] |= kDiepintXfrc;
                    hw.regs[kRegDaint]             |= (1UL << ep);
                    hw.regs[kRegGintsts]           |= kGintstsIep;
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
                    hw.regs[kRegGintsts]           |= kGintstsIep;
                }
                return;
            }
        }
        hw.regs[off] = value;
    }

    static uint32_t nowMs(
        void *pCtx
    )
    {
        return static_cast<SimDwc2Hw *>(pCtx)->nowTick++;
    }

    static void delayMs(
        void    *pCtx,
        uint32_t ms
    )
    {
        static_cast<SimDwc2Hw *>(pCtx)->nowTick += ms;
    }

    static void irqEnable(
        void * /*pCtx*/,
        bool /*bEnable*/
    )
    {
    }

    static void getUid(
        void * /*pCtx*/,
        uint32_t uidOut[3]
    )
    {
        uidOut[0] = 0x12345678U;
        uidOut[1] = 0x9ABCDEF0U;
        uidOut[2] = 0x0F1E2D3CU;
    }

    embrLiteDwc2Platform_t platform()
    {
        return {
            .pCtx      = this,
            .nowMs     = &SimDwc2Hw::nowMs,
            .delayMs   = &SimDwc2Hw::delayMs,
            .irqEnable = &SimDwc2Hw::irqEnable,
            .getUid    = &SimDwc2Hw::getUid,
            .regRead   = &SimDwc2Hw::regRead,
            .regWrite  = &SimDwc2Hw::regWrite,
        };
    }

    void pushSetupAndCheck(
        embrLiteDwc2Cdc_t            *pCdc,
        const std::array<uint8_t, 8> &setup
    )
    {
        const auto wLength = static_cast<uint16_t>(
            static_cast<uint32_t>(setup[6]) |
            (static_cast<uint32_t>(setup[7]) << 8U)
        );
        txCaptured[0].clear();
        rxQueue.push_back(
            RxItem{
                .ep     = 0U,
                .pktSts = 6U,
                .bytes  = {setup.begin(), setup.end()},
            }
        );
        regs[kRegGintsts] |= kGintstsRxflvl;
        reads              = 0U;
        embrLiteDwc2CdcIrqHandler(pCdc);
        regs[0xB08U]      |= kDoepintStup;
        regs[kRegDaint]   |= (1UL << 16U);
        regs[kRegGintsts] |= kGintstsOep;
        reads              = 0U;
        embrLiteDwc2CdcIrqHandler(pCdc);
        for (int i = 0; i < 8 && (regs[kRegGintsts] & kGintstsIep) != 0U; ++i)
        {
            reads = 0U;
            embrLiteDwc2CdcIrqHandler(pCdc);
        }
        if (((setup[0] & 0x80U) != 0U) && (txCaptured[0].size() > wLength))
        {
            std::abort();
        }
    }
};

void
stepStructuredCdc
(
    FuzzedDataProvider  &fdp,
    SimDwc2Hw           &hw,
    embrLiteDwc2Cdc_t   &cdc,
    std::deque<uint8_t> &rxModel
)
{
    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U);
    if (op == 0U)
    {
        std::array<uint8_t, 8> setup{};
        const auto             raw = fdp.ConsumeBytes<uint8_t>(8U);
        if (!raw.empty())
        {
            std::memcpy(setup.data(), raw.data(), raw.size());
        }
        hw.pushSetupAndCheck(&cdc, setup);
    }
    else if (op == 1U)
    {
        const auto   pktLen = fdp.ConsumeIntegralInRange<size_t>(0U, 128U);
        const auto   pkt    = fdp.ConsumeBytes<uint8_t>(pktLen);
        const size_t take   = std::min<size_t>(pkt.size(), 64U);
        for (size_t b = 0U; b < take; ++b)
        {
            if (rxModel.size() < (EMBR_LITE_DWC2_CDC_RX_RING - 1U))
            {
                rxModel.push_back(pkt[b]);
            }
        }
        hw.rxQueue.push_back(
            SimDwc2Hw::RxItem{.ep = 1U, .pktSts = 2U, .bytes = pkt}
        );
        hw.regs[kRegGintsts] |= kGintstsRxflvl;
        hw.reads              = 0U;
        embrLiteDwc2CdcIrqHandler(&cdc);
    }
    else if (op == 2U)
    {
        const auto maxRead =
            fdp.ConsumeIntegralInRange<size_t>(0U, EMBR_LITE_DWC2_CDC_RX_RING);
        std::vector<uint8_t> dst(maxRead, 0U);
        const size_t         got = embrLiteDwc2CdcRead(
            &cdc, maxRead == 0U ? nullptr : dst.data(), maxRead
        );
        const size_t want = std::min(maxRead, rxModel.size());
        if (got != want)
        {
            std::abort();
        }
        for (size_t j = 0U; j < got; ++j)
        {
            if (dst[j] != rxModel.front())
            {
                std::abort();
            }
            rxModel.pop_front();
        }
    }
    else
    {
        const auto txLen = fdp.ConsumeIntegralInRange<size_t>(0U, 130U);
        const auto tx    = fdp.ConsumeBytes<uint8_t>(txLen);
        (void)embrLiteDwc2CdcWrite(
            &cdc, tx.empty() ? nullptr : tx.data(), tx.size()
        );
        embrLiteDwc2CdcIrqHandler(&cdc);
    }
    if ((cdc.rxHead >= EMBR_LITE_DWC2_CDC_RX_RING) ||
        (cdc.rxTail >= EMBR_LITE_DWC2_CDC_RX_RING))
    {
        std::abort();
    }
}

void
testStructuredCdc
(
    FuzzedDataProvider &fdp
)
{
    SimDwc2Hw                  hw;
    const auto                 plat   = hw.platform();
    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = kFakeDwc2Base,
        .rxFifoWords    = 128U,
        .txFifoWords    = {16U, 64U, 16U, 0U},
        .bInternalPhy   = true,
        .bHighSpeedCore = false,
        .epCount        = 4U,
        .gccfgValue     = 0U,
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
    if (!embrLiteDwc2CdcStart(&cdc, &dwcCfg, &identity, &plat))
    {
        std::abort();
    }

    hw.regs[kRegGintsts] |= kGintstsUsbrst | kGintstsEnum;
    embrLiteDwc2CdcIrqHandler(&cdc);
    hw.pushSetupAndCheck(
        &cdc, {0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U}
    );

    std::deque<uint8_t> rxModel;
    const auto          ops = fdp.ConsumeIntegralInRange<size_t>(0U, 24U);
    for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
    {
        stepStructuredCdc(fdp, hw, cdc, rxModel);
    }
    embrLiteDwc2CdcStop(&cdc);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);
    testHostileRegStream(fdp);
    testStructuredCdc(fdp);
    return 0;
}
