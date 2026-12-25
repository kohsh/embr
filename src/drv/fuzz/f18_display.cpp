/**
 * @file f18_display.cpp
 * @brief F-18 fuzzer: ST7789 display init and `embrDrvSt7789FlushRect()` on
 *        a fake SPI bus.
 */

/* ==== Application Includes ================================================ */
#include "DriverFakes.h"

/* ==== Library Includes ==================================================== */
#include <embr/drv/st7789/st7789.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{

using embr::drv::test::FakeGpio;
using embr::drv::test::FakeOs;
using embr::drv::test::FakeSpi;

uint8_t
expectedMadctl
(
    embrDrvDisplayOrientation_t orientation
)
{
    switch (orientation)
    {
        case EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT: return 0x00U;
        case EMBR_DRV_DISPLAY_ORIENTATION_LANDSCAPE: return 0x60U;
        case EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT_INVERTED: return 0xC0U;
        case EMBR_DRV_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED: return 0xA0U;
    }
    return 0U;
}

void
verifySt7789FlushRect
(
    FuzzedDataProvider &fdp,
    embrDrvSt7789Dev_t &lcd,
    FakeSpi            &spi,
    FakeGpio           &cs,
    uint16_t            panelW,
    uint16_t            panelH
)
{
    const bool bInvalidOrder = fdp.ConsumeBool();
    auto       x0 = fdp.ConsumeIntegralInRange<uint16_t>(0U, panelW - 1U);
    auto       x1 = fdp.ConsumeIntegralInRange<uint16_t>(0U, panelW - 1U);
    auto       y0 = fdp.ConsumeIntegralInRange<uint16_t>(0U, panelH - 1U);
    auto       y1 = fdp.ConsumeIntegralInRange<uint16_t>(0U, panelH - 1U);
    if (bInvalidOrder)
    {
        if (x1 >= x0)
        {
            x0 =
                static_cast<uint16_t>(std::min<uint16_t>(panelW - 1U, x1 + 1U));
            if (x1 >= x0)
            {
                x1 = 0U;
                x0 = 1U;
            }
        }
    }
    else
    {
        if (x0 > x1)
        {
            std::swap(x0, x1);
        }
        if (y0 > y1)
        {
            std::swap(y0, y1);
        }
        // Keep pixel payload within uint16_t SPI transfer length (<= 65535 B).
        const auto     w    = static_cast<uint32_t>(x1 - x0 + 1U);
        const uint32_t maxH = 32767U / w;
        if (static_cast<uint32_t>(y1 - y0 + 1U) > maxH)
        {
            y1 = static_cast<uint16_t>(y0 + maxH - 1U);
        }
    }

    if ((x1 < x0) || (y1 < y0))
    {
        std::vector<uint16_t> dummy(4U, 0x1234U);
        embrDrvSt7789FlushRect(&lcd, x0, y0, x1, y1, dummy.data());
        if (!spi.transfers.empty())
        {
            std::abort();
        }
        return;
    }

    const uint32_t        pixelCount = static_cast<uint32_t>(x1 - x0 + 1U) *
                                       static_cast<uint32_t>(y1 - y0 + 1U);
    const uint32_t        byteCount  = pixelCount * 2U;
    std::vector<uint16_t> pixels(pixelCount);
    const auto            seed = fdp.ConsumeIntegral<uint16_t>();
    for (uint32_t i = 0U; i < pixelCount; ++i)
    {
        pixels[i] = static_cast<uint16_t>(seed + (i * 0x0103U));
    }
    const std::vector<uint16_t> origPixels = pixels;

    embrDrvSt7789FlushRect(&lcd, x0, y0, x1, y1, pixels.data());

    // Expect 6 SPI transfers: CASET(1), data(4), RASET(1), data(4),
    // RAMWR(1), pixels(byteCount).
    if (spi.transfers.size() != 6U)
    {
        std::abort();
    }
    const auto &casetCmd  = spi.transfers[0];
    const auto &casetData = spi.transfers[1];
    const auto &rasetCmd  = spi.transfers[2];
    const auto &rasetData = spi.transfers[3];
    const auto &ramwrCmd  = spi.transfers[4];
    const auto &pixelTx   = spi.transfers[5];

    if (casetCmd.bDcIsData || !casetCmd.bCsWasLow ||
        (casetCmd.bytes != std::vector<uint8_t>{0x2AU}) ||
        !casetData.bDcIsData || !casetData.bCsWasLow ||
        (casetData.bytes.size() != 4U) || rasetCmd.bDcIsData ||
        !rasetCmd.bCsWasLow ||
        (rasetCmd.bytes != std::vector<uint8_t>{0x2BU}) ||
        !rasetData.bDcIsData || !rasetData.bCsWasLow ||
        (rasetData.bytes.size() != 4U) || ramwrCmd.bDcIsData ||
        !ramwrCmd.bCsWasLow || (ramwrCmd.bytes != std::vector<uint8_t>{0x2CU}))
    {
        std::abort();
    }

    const auto txX0 = static_cast<uint16_t>(
        (static_cast<uint32_t>(casetData.bytes[0]) << 8U) | casetData.bytes[1]
    );
    const auto txX1 = static_cast<uint16_t>(
        (static_cast<uint32_t>(casetData.bytes[2]) << 8U) | casetData.bytes[3]
    );
    const auto txY0 = static_cast<uint16_t>(
        (static_cast<uint32_t>(rasetData.bytes[0]) << 8U) | rasetData.bytes[1]
    );
    const auto txY1 = static_cast<uint16_t>(
        (static_cast<uint32_t>(rasetData.bytes[2]) << 8U) | rasetData.bytes[3]
    );
    if ((txX0 != x0) || (txX1 != x1) || (txY0 != y0) || (txY1 != y1) ||
        (txX1 >= panelW) || (txY1 >= panelH))
    {
        std::abort();
    }

    if (!pixelTx.bDcIsData || !pixelTx.bCsWasLow ||
        (pixelTx.bytes.size() != byteCount))
    {
        std::abort();
    }
    for (uint32_t i = 0U; i < pixelCount; ++i)
    {
        const auto   hi  = static_cast<uint8_t>(origPixels[i] >> 8U);
        const auto   lo  = static_cast<uint8_t>(origPixels[i] & 0xFFU);
        const size_t idx = static_cast<size_t>(i) * 2U;
        if ((pixelTx.bytes[idx] != hi) || (pixelTx.bytes[idx + 1U] != lo))
        {
            std::abort();
        }
    }

    if (lcd.bDmaBusy)
    {
        embrDrvSt7789OnTxCpltIsr(&lcd);
    }
    embrDrvSt7789WaitIdle(&lcd);
    if (!cs.bLevel || lcd.bDmaBusy)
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

    static constexpr embrDrvDisplayOrientation_t kOrientations[] = {
        EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT,
        EMBR_DRV_DISPLAY_ORIENTATION_LANDSCAPE,
        EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT_INVERTED,
        EMBR_DRV_DISPLAY_ORIENTATION_LANDSCAPE_INVERTED,
    };

    const auto oriIdx      = fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U);
    const auto orientation = kOrientations[oriIdx];
    const auto pixelFormat = EMBR_DRV_DISPLAY_PIXEL_FORMAT_RGB565;

    FakeGpio cs;
    FakeGpio dc;
    FakeGpio rst;
    FakeSpi  spi{
        .pCs       = &cs,
        .pDc       = &dc,
        .bDmaOk    = fdp.ConsumeBool(),
        .transfers = {},
    };
    FakeOs os;
    os.bSchedulerRunning = fdp.ConsumeBool();
    int   semTok         = 1;
    auto *pSem =
        fdp.ConsumeBool() ? reinterpret_cast<embrOsSem_t *>(&semTok) : nullptr;

    embrDrvSt7789Dev_t          lcd{};
    const embrDrvSt7789Config_t cfg = {
        .pSpiCfg     = nullptr,
        .pCsCfg      = nullptr,
        .pDcCfg      = nullptr,
        .pRstCfg     = nullptr,
        .spi         = spi.asHal(),
        .cs          = cs.asHal(),
        .dc          = dc.asHal(),
        .rst         = rst.asHal(),
        .os          = os.asOs(),
        .pDmaDoneSem = pSem,
        .orientation = orientation,
        .pixelFormat = pixelFormat,
    };

    if (!embrDrvSt7789Init(&lcd, &cfg) ||
        (lcd.madctl != expectedMadctl(orientation)))
    {
        std::abort();
    }

    const bool bPortrait =
        (orientation == EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT) ||
        (orientation == EMBR_DRV_DISPLAY_ORIENTATION_PORTRAIT_INVERTED);
    const uint16_t panelW = bPortrait ? 240U : 320U;
    const uint16_t panelH = bPortrait ? 320U : 240U;

    const auto rects = fdp.ConsumeIntegralInRange<size_t>(1U, 10U);
    for (size_t r = 0U; (r < rects) && (fdp.remaining_bytes() > 0U); ++r)
    {
        spi.transfers.clear();
        spi.bDmaOk           = fdp.ConsumeBool();
        os.bSchedulerRunning = fdp.ConsumeBool();
        os.onSemTake         = [&]
        {
            if (lcd.bDmaBusy)
            {
                embrDrvSt7789OnTxCpltIsr(&lcd);
            }
        };
        verifySt7789FlushRect(fdp, lcd, spi, cs, panelW, panelH);
    }
    return 0;
}
