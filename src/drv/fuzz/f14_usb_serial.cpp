/**
 * @file f14_usb_serial.cpp
 * @brief F-14 fuzzer: USB CDC-ACM driver (`embr::drv_serial_usb`) setup,
 *        data, bus events, ring invariants, and post-reset enumeration.
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/serial_usb/serial_usb.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

namespace
{

using embr::drv::test::FakeOs;
using embr::drv::test::FakeUsbPcd;

struct UsbOracle
{
    std::deque<uint8_t> rxModel;
    bool                bCtrlInPhase = false;
    uint16_t            ctrlWLength  = 0U;
    uint16_t            ctrlBytesOut = 0U;
};

void
checkRingInvariant
(
    const embrDrvSerialUsbDev_t &dev,
    const UsbOracle             &oracle
)
{
    const uint32_t used = dev.rxHead - dev.rxTail;
    if (used > EMBR_DRV_SERIAL_USB_RX_RING_SIZE)
    {
        std::abort();
    }
    if (used != oracle.rxModel.size())
    {
        std::abort();
    }
}

size_t
countEp0BytesSince
(
    const FakeUsbPcd &pcd,
    size_t            startIdx
)
{
    size_t total = 0U;
    for (size_t i = startIdx; i < pcd.txLog.size(); ++i)
    {
        if (pcd.txLog[i].epAddr == 0x00U)
        {
            total += pcd.txLog[i].data.size();
        }
    }
    return total;
}

void
runSetup
(
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    UsbOracle             &oracle,
    const uint8_t          setup[8]
)
{
    const auto wLength = static_cast<uint16_t>(
        static_cast<uint32_t>(setup[6]) |
        (static_cast<uint32_t>(setup[7]) << 8U)
    );
    const size_t logBefore = pcd.txLog.size();
    embrDrvSerialUsbOnSetupIsr(&dev, setup);

    const size_t sent   = countEp0BytesSince(pcd, logBefore);
    oracle.ctrlWLength  = wLength;
    oracle.ctrlBytesOut = static_cast<uint16_t>(sent);
    oracle.bCtrlInPhase = (dev.ep0State == EMBR_DRV_SERIAL_USB_EP0_DATA_IN) ||
                          ((setup[0] & 0x80U) != 0U && sent > 0U);
    if (oracle.bCtrlInPhase && (oracle.ctrlBytesOut > oracle.ctrlWLength))
    {
        std::abort();
    }
}

void
runEp0DataIn
(
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    UsbOracle             &oracle
)
{
    const bool   bWasDataIn = (dev.ep0State == EMBR_DRV_SERIAL_USB_EP0_DATA_IN);
    const size_t logBefore  = pcd.txLog.size();
    embrDrvSerialUsbOnDataInIsr(&dev, 0U);
    const size_t sent = countEp0BytesSince(pcd, logBefore);
    if (bWasDataIn)
    {
        // An empty packet ends a transfer that is shorter than asked for: after
        // a whole one it would be taken for the next stage.
        if ((pcd.txLog.size() > logBefore) && (sent == 0U) &&
            (oracle.ctrlBytesOut >= oracle.ctrlWLength))
        {
            std::abort();
        }
        oracle.ctrlBytesOut = static_cast<uint16_t>(oracle.ctrlBytesOut + sent);
        if (oracle.ctrlBytesOut > oracle.ctrlWLength)
        {
            std::abort();
        }
    }
}

void
drainEp0
(
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    UsbOracle             &oracle
)
{
    for (int i = 0;
         i < 8 && (dev.ep0State == EMBR_DRV_SERIAL_USB_EP0_DATA_IN ||
                   dev.ep0State == EMBR_DRV_SERIAL_USB_EP0_STATUS_IN);
         ++i)
    {
        runEp0DataIn(dev, pcd, oracle);
    }
}

void
verifyReadMatchesModel
(
    embrDrvSerialUsbDev_t &dev,
    UsbOracle             &oracle,
    size_t                 maxLen
)
{
    std::vector<uint8_t> dst(maxLen, 0U);
    const size_t         got =
        embrDrvSerialUsbRead(&dev, maxLen == 0U ? nullptr : dst.data(), maxLen);
    const size_t want = std::min(maxLen, oracle.rxModel.size());
    if (got != want)
    {
        std::abort();
    }
    for (size_t i = 0U; i < got; ++i)
    {
        if (dst[i] != oracle.rxModel.front())
        {
            std::abort();
        }
        oracle.rxModel.pop_front();
    }
    checkRingInvariant(dev, oracle);
}

void
verifyCleanEnumerationAfterReset
(
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    FakeOs                &os,
    UsbOracle             &oracle
)
{
    // Drain any unread bytes still buffered before reset.
    verifyReadMatchesModel(dev, oracle, EMBR_DRV_SERIAL_USB_RX_RING_SIZE);

    embrDrvSerialUsbOnResetIsr(&dev);
    oracle.bCtrlInPhase = false;
    if (embrDrvSerialUsbIsReady(&dev) || embrDrvSerialUsbIsDtrActive(&dev))
    {
        std::abort();
    }

    // 1. GET_DESCRIPTOR(DEVICE, 18 bytes).
    pcd.txLog.clear();
    const uint8_t getDev[8] = {
        0x80U, 0x06U, 0x00U, 0x01U, 0x00U, 0x00U, 18U, 0x00U,
    };
    runSetup(dev, pcd, oracle, getDev);
    drainEp0(dev, pcd, oracle);
    if (pcd.txLog.empty() || pcd.txLog[0].epAddr != 0x00U ||
        pcd.txLog[0].data.size() != 18U || pcd.txLog[0].data[8] != 0x34U ||
        pcd.txLog[0].data[9] != 0x12U)
    {
        std::abort();
    }

    // 2. SET_ADDRESS(7).
    const uint8_t setAddr[8] = {
        0x00U, 0x05U, 0x07U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    runSetup(dev, pcd, oracle, setAddr);
    drainEp0(dev, pcd, oracle);
    if (pcd.address != 7U)
    {
        std::abort();
    }

    // 3. SET_CONFIGURATION(1).
    const uint8_t setCfg[8] = {
        0x00U, 0x09U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    runSetup(dev, pcd, oracle, setCfg);
    drainEp0(dev, pcd, oracle);
    if (!embrDrvSerialUsbIsReady(&dev))
    {
        std::abort();
    }

    // 4. SET_CONTROL_LINE_STATE(DTR=1).
    const uint8_t setDtr[8] = {
        0x21U, 0x22U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
    };
    runSetup(dev, pcd, oracle, setDtr);
    drainEp0(dev, pcd, oracle);
    if (!embrDrvSerialUsbIsDtrActive(&dev))
    {
        std::abort();
    }

    // 5. Bulk OUT -> Read round-trip.
    if (pcd.pArmedRxBuf == nullptr)
    {
        std::abort();
    }
    const std::array<uint8_t, 4> rxProbe = {0xDEU, 0xADU, 0xBEU, 0xEFU};
    std::memcpy(pcd.pArmedRxBuf, rxProbe.data(), rxProbe.size());
    pcd.lastRxCount = static_cast<uint32_t>(rxProbe.size());
    embrDrvSerialUsbOnDataOutIsr(&dev, 1U);
    for (const uint8_t b : rxProbe)
    {
        oracle.rxModel.push_back(b);
    }
    verifyReadMatchesModel(dev, oracle, 16U);

    // 6. Bulk IN Write round-trip.
    pcd.txLog.clear();
    os.bSchedulerRunning = true;
    os.semCount          = 0;
    os.onSemTake         = [&]
    {
        embrDrvSerialUsbOnDataInIsr(&dev, 1U);
        embrDrvSerialUsbOnDataInIsr(&dev, 1U);
    };
    const std::array<uint8_t, 3> txProbe = {0xCAU, 0xFEU, 0x42U};
    if (!embrDrvSerialUsbWrite(&dev, txProbe.data(), txProbe.size()))
    {
        std::abort();
    }
    if (pcd.txLog.size() != 1U || pcd.txLog[0].epAddr != 0x81U ||
        pcd.txLog[0].data !=
            std::vector<uint8_t>(txProbe.begin(), txProbe.end()))
    {
        std::abort();
    }
}

/** @brief Streams @p packets full packets, each read at once, so that the data
 *         crosses the end of the ring. */
void
stepStreamOp
(
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    UsbOracle             &oracle,
    size_t                 packets
)
{
    uint8_t value = 1U;
    for (size_t p = 0U; (p < packets) && (pcd.pArmedRxBuf != nullptr); ++p)
    {
        verifyReadMatchesModel(dev, oracle, EMBR_DRV_SERIAL_USB_RX_RING_SIZE);
        for (uint32_t i = 0U; i < EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT; ++i)
        {
            pcd.pArmedRxBuf[i] = value;
            oracle.rxModel.push_back(value);
            value = static_cast<uint8_t>((value * 5U) + 1U);
        }
        pcd.lastRxCount = EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT;
        embrDrvSerialUsbOnDataOutIsr(&dev, 1U);
        checkRingInvariant(dev, oracle);
    }
}

void
stepDataOutOp
(
    FuzzedDataProvider    &fdp,
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    UsbOracle             &oracle
)
{
    if (fdp.ConsumeBool())
    {
        if (pcd.pEp0RxBuf != nullptr && pcd.ep0RxMax >= 7U)
        {
            const auto lc = fdp.ConsumeBytes<uint8_t>(7U);
            std::memset(pcd.pEp0RxBuf, 0, 7U);
            if (!lc.empty())
            {
                std::memcpy(pcd.pEp0RxBuf, lc.data(), lc.size());
            }
        }
        embrDrvSerialUsbOnDataOutIsr(&dev, 0U);
        (void)embrDrvSerialUsbLineCodingBaud(&dev);
    }
    else if (pcd.pArmedRxBuf != nullptr)
    {
        const auto pktLen = fdp.ConsumeIntegralInRange<uint32_t>(
            0U, EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT + 16U
        );
        const uint32_t bufFill =
            std::min<uint32_t>(pktLen, EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT);
        const auto pkt = fdp.ConsumeBytes<uint8_t>(bufFill);
        if (!pkt.empty())
        {
            std::memcpy(pcd.pArmedRxBuf, pkt.data(), pkt.size());
        }
        if (pkt.size() < bufFill)
        {
            std::memset(pcd.pArmedRxBuf + pkt.size(), 0, bufFill - pkt.size());
        }
        pcd.lastRxCount = pktLen;
        for (uint32_t i = 0U; i < bufFill; ++i)
        {
            if (oracle.rxModel.size() < EMBR_DRV_SERIAL_USB_RX_RING_SIZE)
            {
                oracle.rxModel.push_back(pcd.pArmedRxBuf[i]);
            }
        }
        embrDrvSerialUsbOnDataOutIsr(&dev, 1U);
    }
}

void
stepWriteOp
(
    FuzzedDataProvider    &fdp,
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    FakeOs                &os
)
{
    const auto writeLen = fdp.ConsumeIntegralInRange<size_t>(
        0U, EMBR_DRV_SERIAL_USB_TX_BUF_SIZE + 16U
    );
    const auto payload        = fdp.ConsumeBytes<uint8_t>(writeLen);
    const bool bAllowComplete = fdp.ConsumeBool();
    const bool bReadyBefore   = embrDrvSerialUsbIsReady(&dev);
    os.bSchedulerRunning      = fdp.ConsumeBool();
    os.semCount               = 0;
    os.onSemTake              = [&dev, bAllowComplete]
    {
        if (bAllowComplete)
        {
            embrDrvSerialUsbOnDataInIsr(&dev, 1U);
            embrDrvSerialUsbOnDataInIsr(&dev, 1U);
        }
    };
    // A write that timed out may still owe the host its zero-length packet,
    // which goes out before this one's data.
    const bool   bOwedZlp  = dev.bTxBusy && dev.bTxNeedsZlp;
    const size_t logBefore = pcd.txLog.size();
    const bool   bOk       = embrDrvSerialUsbWrite(
        &dev, payload.empty() ? nullptr : payload.data(), payload.size()
    );
    os.onSemTake = {};
    const bool bValidArgs =
        bReadyBefore && !payload.empty() &&
        (payload.size() <= EMBR_DRV_SERIAL_USB_TX_BUF_SIZE) &&
        os.bSchedulerRunning;
    if (bOk != (bValidArgs && bAllowComplete))
    {
        std::abort();
    }
    if (!bOk)
    {
        return;
    }

    std::vector<uint8_t> logged;
    size_t               ep1Entries = 0U;
    for (size_t i = logBefore; i < pcd.txLog.size(); ++i)
    {
        if (pcd.txLog[i].epAddr == 0x81U)
        {
            ++ep1Entries;
            logged.insert(
                logged.end(), pcd.txLog[i].data.begin(), pcd.txLog[i].data.end()
            );
        }
    }
    const bool bOwnZlp =
        (payload.size() % EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT) == 0U;
    const size_t wantEntries = 1U + (bOwnZlp ? 1U : 0U) + (bOwedZlp ? 1U : 0U);
    if ((ep1Entries != wantEntries) || (logged != payload))
    {
        std::abort();
    }
}

void
stepUsbOp
(
    FuzzedDataProvider    &fdp,
    embrDrvSerialUsbDev_t &dev,
    FakeUsbPcd            &pcd,
    FakeOs                &os,
    UsbOracle             &oracle
)
{
    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 12U);
    switch (op)
    {
        case 0U:
        {
            std::array<uint8_t, 8> setup{};
            const auto             raw = fdp.ConsumeBytes<uint8_t>(8U);
            if (!raw.empty())
            {
                std::memcpy(setup.data(), raw.data(), raw.size());
            }
            runSetup(dev, pcd, oracle, setup.data());
            break;
        }
        case 1U:
        {
            static constexpr std::array<uint8_t, 13> kReqs = {
                0x00U, 0x01U, 0x03U, 0x05U, 0x06U, 0x08U, 0x09U,
                0x0AU, 0x0BU, 0x20U, 0x21U, 0x22U, 0x23U,
            };
            static constexpr std::array<uint8_t, 3> kBmTypes = {
                0x80U,
                0x21U,
                0x00U,
            };
            const uint8_t bm =
                kBmTypes[fdp.ConsumeIntegralInRange<size_t>(0U, 2U)];
            const uint8_t req =
                kReqs[fdp.ConsumeIntegralInRange<size_t>(0U, 12U)];
            const auto    wVal = fdp.ConsumeIntegral<uint16_t>();
            const auto    wIdx = fdp.ConsumeIntegral<uint16_t>();
            const auto    wLen = fdp.ConsumeIntegralInRange<uint16_t>(0U, 256U);
            const uint8_t setup[8] = {
                bm,
                req,
                static_cast<uint8_t>(wVal & 0xFFU),
                static_cast<uint8_t>(wVal >> 8U),
                static_cast<uint8_t>(wIdx & 0xFFU),
                static_cast<uint8_t>(wIdx >> 8U),
                static_cast<uint8_t>(wLen & 0xFFU),
                static_cast<uint8_t>(wLen >> 8U),
            };
            runSetup(dev, pcd, oracle, setup);
            break;
        }
        case 2U:
        {
            const uint8_t ep = fdp.ConsumeBool() ? 0U : 1U;
            if (ep == 0U)
            {
                runEp0DataIn(dev, pcd, oracle);
            }
            else
            {
                embrDrvSerialUsbOnDataInIsr(&dev, ep);
            }
            break;
        }
        case 3U: stepDataOutOp(fdp, dev, pcd, oracle); break;
        case 4U:
        {
            const auto maxLen = fdp.ConsumeIntegralInRange<size_t>(
                0U, EMBR_DRV_SERIAL_USB_RX_RING_SIZE + 32U
            );
            verifyReadMatchesModel(dev, oracle, maxLen);
            break;
        }
        case 5U: stepWriteOp(fdp, dev, pcd, os); break;
        case 6U:
            embrDrvSerialUsbOnResetIsr(&dev);
            oracle.bCtrlInPhase = false;
            break;
        case 7U: embrDrvSerialUsbOnSuspendIsr(&dev); break;
        case 8U: embrDrvSerialUsbOnResumeIsr(&dev); break;
        case 9U:
            embrDrvSerialUsbOnDisconnectIsr(&dev);
            oracle.bCtrlInPhase = false;
            break;
        case 11U:
            stepStreamOp(
                dev, pcd, oracle, fdp.ConsumeIntegralInRange<size_t>(1U, 40U)
            );
            break;
        case 12U:
        {
            // GET_DESCRIPTOR, asking for lengths around the packet size.
            static constexpr uint8_t kTypes[]   = {1U, 2U, 3U, 6U, 7U};
            static constexpr uint8_t kLengths[] = {0U,  8U,  18U,  63U,
                                                   64U, 65U, 128U, 255U};
            const uint8_t            setup[8]   = {
                0x80U,
                0x06U,
                fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U),
                fdp.PickValueInArray(kTypes),
                0U,
                0U,
                fdp.PickValueInArray(kLengths),
                0U,
            };
            runSetup(dev, pcd, oracle, setup);
            drainEp0(dev, pcd, oracle);
            break;
        }
        case 10U:
            (void)embrDrvSerialUsbTakeEvents(&dev);
            (void)embrDrvSerialUsbIsDtrActive(&dev);
            break;
        default: break;
    }
    checkRingInvariant(dev, oracle);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    FakeUsbPcd pcd;
    FakeOs     os;
    os.bSchedulerRunning = true;

    embrDrvSerialUsbDev_t          dev{};
    const embrDrvSerialUsbConfig_t cfg = {
        .pPcdCfg       = nullptr,
        .pcd           = pcd.asHal(),
        .os            = os.asOs(),
        .pTxDoneSem    = nullptr,
        .pTxMutex      = nullptr,
        .pRxNotifyTask = nullptr,
        .vid           = 0x1234U,
        .pid           = 0x5678U,
        .pManufacturer = "Embr",
        .pProduct      = "Embr CDC",
        .pSerialPrefix = "FZZ-",
    };
    if (!embrDrvSerialUsbInit(&dev, &cfg))
    {
        std::abort();
    }

    UsbOracle  oracle;
    const auto steps = fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
    for (size_t s = 0U; (s < steps) && (fdp.remaining_bytes() > 0U); ++s)
    {
        stepUsbOp(fdp, dev, pcd, os, oracle);
    }

    verifyCleanEnumerationAfterReset(dev, pcd, os, oracle);
    return 0;
}
