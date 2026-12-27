/**
 * @file f16_uart.cpp
 * @brief F-16 fuzzer: UART serial driver (`embr::drv_serial_uart`) RX/TX order
 *        and overflow handling.
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/serial_uart/serial_uart.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <vector>

namespace
{

using embr::drv::test::FakeOs;
using embr::drv::test::FakeUart;

void
checkRingInvariant
(
    const embrDrvSerialUartDev_t &dev,
    const std::deque<uint8_t>    &rxModel
)
{
    const uint32_t used = dev.rxHead - dev.rxTail;
    if ((used > EMBR_DRV_SERIAL_UART_RX_RING_SIZE) ||
        (used != rxModel.size()) ||
        (dev.txPos > EMBR_DRV_SERIAL_UART_TX_BUF_SIZE))
    {
        std::abort();
    }
}

void
readAndVerify
(
    embrDrvSerialUartDev_t &dev,
    std::deque<uint8_t>    &rxModel,
    size_t                  maxLen
)
{
    std::vector<uint8_t> dst(maxLen, 0U);
    const size_t         got = embrDrvSerialUartRead(
        &dev, maxLen == 0U ? nullptr : dst.data(), maxLen
    );
    const size_t want = std::min(maxLen, rxModel.size());
    if (got != want)
    {
        std::abort();
    }
    for (size_t i = 0U; i < got; ++i)
    {
        if (dst[i] != rxModel.front())
        {
            std::abort();
        }
        rxModel.pop_front();
    }
    checkRingInvariant(dev, rxModel);
}

void
feedRxBytes
(
    embrDrvSerialUartDev_t &dev,
    std::deque<uint8_t>    &rxModel,
    size_t                  count,
    uint8_t                 seed,
    bool                    bConstantDelta
)
{
    for (size_t i = 0U; i < count; ++i)
    {
        const auto b = bConstantDelta ? static_cast<uint8_t>(seed + i) : seed;
        if (rxModel.size() < EMBR_DRV_SERIAL_UART_RX_RING_SIZE)
        {
            rxModel.push_back(b);
        }
        embrDrvSerialUartOnRxByteIsr(&dev, b);
    }
}

/** @brief Whether a write has left its mutex locked. */
bool
isLocked
(
    embrDrvSerialUartDev_t &dev
)
{
    FakeOs::setRunning(true);
    // This task may lock it, unless it still holds it.
    return embrOsMutexLock(&dev.txMutex, 0U) != EMBR_OS_OK ||
           embrOsMutexUnlock(&dev.txMutex) != EMBR_OS_OK;
}

void
exerciseTxWrite
(
    FuzzedDataProvider     &fdp,
    embrDrvSerialUartDev_t &dev,
    FakeUart               &hw,
    FakeOs                 &os,
    std::vector<uint8_t>   &txPollingModel,
    std::vector<uint8_t>   &txIsrModel
)
{
    const auto writeLen = fdp.ConsumeIntegralInRange<size_t>(
        0U, EMBR_DRV_SERIAL_UART_TX_BUF_SIZE + 16U
    );
    const auto payload = fdp.ConsumeBytes<uint8_t>(writeLen);
    const bool bUseIrq = fdp.ConsumeBool();
    const bool bDrain  = fdp.ConsumeBool();
    FakeOs::setRunning(bUseIrq);
    os.onWait = [&dev, &hw, bDrain]
    {
        if (bDrain)
        {
            while (hw.bTxIrqEnabled)
            {
                embrDrvSerialUartOnTxEmptyIsr(&dev);
            }
        }
    };
    const bool bValid = !payload.empty() &&
                        (payload.size() <= EMBR_DRV_SERIAL_UART_TX_BUF_SIZE);
    const bool bOk    = embrDrvSerialUartWrite(
        &dev, payload.empty() ? nullptr : payload.data(), payload.size()
    );
    os.onWait          = {};
    const bool bWantOk = bValid && (!bUseIrq || bDrain);
    if (bOk != bWantOk)
    {
        std::abort();
    }
    if (bOk)
    {
        auto &dst = bUseIrq ? txIsrModel : txPollingModel;
        dst.insert(dst.end(), payload.begin(), payload.end());
    }
    if ((hw.blockingTx != txPollingModel) || (hw.isrTx != txIsrModel) ||
        isLocked(dev) || hw.bTxIrqEnabled)
    {
        std::abort();
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    FakeUart hw;
    FakeOs   os;

    embrDrvSerialUartDev_t          dev{};
    const embrDrvSerialUartConfig_t cfg = {
        .pUartCfg   = nullptr,
        .uart       = hw.asHal(),
        .rxTask     = FakeOs::task(),
        .rxSignal   = FakeOs::kSignal,
        .rxWakeByte = fdp.ConsumeIntegral<uint8_t>(),
    };
    if (!embrDrvSerialUartInit(&dev, &cfg) || !hw.bRxIrqEnabled)
    {
        std::abort();
    }

    std::deque<uint8_t>  rxModel;
    std::vector<uint8_t> txPollingModel;
    std::vector<uint8_t> txIsrModel;

    const auto steps = fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
    for (size_t s = 0U; (s < steps) && (fdp.remaining_bytes() > 0U); ++s)
    {
        const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
        switch (op)
        {
            case 0U:
            {
                const auto count = fdp.ConsumeIntegralInRange<size_t>(0U, 256U);
                const auto bytes = fdp.ConsumeBytes<uint8_t>(count);
                for (const uint8_t b : bytes)
                {
                    feedRxBytes(dev, rxModel, 1U, b, false);
                }
                break;
            }
            case 1U:
            {
                // Overflow burst when requested to test drop behavior.
                const auto burstLen =
                    fdp.ConsumeIntegralInRange<size_t>(0U, 2200U);
                const auto seed = fdp.ConsumeIntegral<uint8_t>();
                feedRxBytes(dev, rxModel, burstLen, seed, true);
                break;
            }
            case 2U:
            {
                const auto maxLen = fdp.ConsumeIntegralInRange<size_t>(
                    0U, EMBR_DRV_SERIAL_UART_RX_RING_SIZE + 16U
                );
                readAndVerify(dev, rxModel, maxLen);
                break;
            }
            case 3U:
                exerciseTxWrite(fdp, dev, hw, os, txPollingModel, txIsrModel);
                break;
            case 4U:
            {
                embrDrvSerialUartOnTxEmptyIsr(&dev);
                if ((hw.isrTx != txIsrModel) || hw.bTxIrqEnabled)
                {
                    std::abort();
                }
                break;
            }
            default: break;
        }
        checkRingInvariant(dev, rxModel);
    }

    // Drain everything remaining and verify exact order.
    readAndVerify(dev, rxModel, EMBR_DRV_SERIAL_UART_RX_RING_SIZE);
    if (!rxModel.empty())
    {
        std::abort();
    }
    return 0;
}
