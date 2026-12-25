/**
 * @file f20_panel_tools.cpp
 * @brief F-20 fuzzer: `FrameStreamParser`, `parseFrameHeader()`,
 *        `parseUsbHostState()`, `parsePanelSimOptions()`, `parseTimedArg()`,
 *        `wrapPanelText()`, and `KnobController`.
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/KnobController.h>
#include <embr/sim/panel/PanelCli.h>
#include <embr/sim/panel/PanelProtocol.h>
#include <embr/sim/panel/UsbHostLink.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{

using embr::sim::FrameStreamParser;
using embr::sim::KnobController;
using embr::sim::KnobWidget;
using embr::sim::PanelCommand;
using embr::sim::PanelFrame;
using embr::sim::PanelSimOptions;
using embr::sim::UsbHostState;

constexpr uint16_t kTestWidth  = 4U;
constexpr uint16_t kTestHeight = 3U;

std::vector<uint8_t>
encodePanelFrame
(
    bool                         bLed,
    uint8_t                      backlightPct,
    uint16_t                     width,
    uint16_t                     height,
    const std::vector<uint16_t> &pixels
)
{
    std::vector<uint8_t> out(
        embr::sim::kFrameHeaderSize + (pixels.size() * 2U), 0U
    );
    out[0] = static_cast<uint8_t>('V');
    out[1] = static_cast<uint8_t>('F');
    out[2] = bLed ? 1U : 0U;
    out[3] = backlightPct;
    out[4] = static_cast<uint8_t>(width & 0xFFU);
    out[5] = static_cast<uint8_t>(width >> 8U);
    out[6] = static_cast<uint8_t>(height & 0xFFU);
    out[7] = static_cast<uint8_t>(height >> 8U);
    for (size_t i = 0U; i < pixels.size(); ++i)
    {
        out[8U + (i * 2U)]      = static_cast<uint8_t>(pixels[i] & 0xFFU);
        out[8U + (i * 2U) + 1U] = static_cast<uint8_t>(pixels[i] >> 8U);
    }
    return out;
}

bool
equalFrames
(
    const PanelFrame &a,
    const PanelFrame &b
)
{
    return (a.header.bLedOn == b.header.bLedOn) &&
           (a.header.backlightPct == b.header.backlightPct) &&
           (a.header.width == b.header.width) &&
           (a.header.height == b.header.height) && (a.pixels == b.pixels);
}

/** @brief Every frame in @p stream, found with all of it at hand. A header that
 *         is cut short takes the bytes that follow as its pixels: the format
 *         has no checksum to tell. */
std::vector<PanelFrame>
framesInWholeStream
(
    const std::vector<uint8_t> &stream
)
{
    constexpr size_t kPixels = static_cast<size_t>(kTestWidth) * kTestHeight;
    constexpr size_t kFrame  = 8U + (kPixels * 2U);
    std::vector<PanelFrame> frames;
    size_t                  pos = 0U;
    while ((pos + kFrame) <= stream.size())
    {
        const uint8_t *pAt = &stream[pos];
        if ((pAt[0] != 'V') || (pAt[1] != 'F') || (pAt[4] != kTestWidth) ||
            (pAt[5] != 0U) || (pAt[6] != kTestHeight) || (pAt[7] != 0U))
        {
            ++pos;
            continue;
        }
        PanelFrame frame{};
        frame.header.bLedOn       = pAt[2] != 0U;
        frame.header.backlightPct = std::min<uint8_t>(pAt[3], 100U);
        frame.header.width        = kTestWidth;
        frame.header.height       = kTestHeight;
        for (size_t i = 0U; i < kPixels; ++i)
        {
            frame.pixels.push_back(
                static_cast<uint16_t>(
                    static_cast<uint32_t>(pAt[8U + (i * 2U)]) |
                    (static_cast<uint32_t>(pAt[9U + (i * 2U)]) << 8U)
                )
            );
        }
        frames.push_back(frame);
        pos += kFrame;
    }
    return frames;
}

void
testFrameHeaderAndStream
(
    FuzzedDataProvider &fdp
)
{
    // 1. Direct parseFrameHeader() check.
    {
        const auto hdrLen = fdp.ConsumeIntegralInRange<size_t>(0U, 16U);
        const auto hdr    = fdp.ConsumeBytes<uint8_t>(hdrLen);
        const auto w      = fdp.ConsumeIntegralInRange<uint16_t>(0U, 16U);
        const auto h      = fdp.ConsumeIntegralInRange<uint16_t>(0U, 16U);
        const auto got    = embr::sim::parseFrameHeader(
            hdr.empty() ? nullptr : hdr.data(), hdr.size(), w, h
        );
        const bool bValid = (hdr.size() >= 8U) && (hdr[0] == 'V') &&
                            (hdr[1] == 'F') &&
                            ((static_cast<uint32_t>(hdr[4]) |
                              (static_cast<uint32_t>(hdr[5]) << 8U)) == w) &&
                            ((static_cast<uint32_t>(hdr[6]) |
                              (static_cast<uint32_t>(hdr[7]) << 8U)) == h);
        if (got.has_value() != bValid)
        {
            std::abort();
        }
        if (got.has_value() &&
            ((got->bLedOn != (hdr[2] != 0U)) ||
             (got->backlightPct != std::min<uint8_t>(hdr[3], 100U))))
        {
            std::abort();
        }
    }

    // 2. FrameStreamParser: resynchronizes after garbage and matches across chunkings.
    std::vector<uint8_t> stream;
    const auto           segs = fdp.ConsumeIntegralInRange<size_t>(0U, 5U);
    for (size_t s = 0U; s < segs; ++s)
    {
        if (fdp.ConsumeBool())
        {
            const auto noiseLen = fdp.ConsumeIntegralInRange<size_t>(0U, 32U);
            const auto noise    = fdp.ConsumeBytes<uint8_t>(noiseLen);
            stream.insert(stream.end(), noise.begin(), noise.end());
        }
        else
        {
            const bool                  bLed = fdp.ConsumeBool();
            const auto                  bl   = fdp.ConsumeIntegral<uint8_t>();
            const std::vector<uint16_t> px(
                static_cast<size_t>(kTestWidth) * kTestHeight,
                fdp.ConsumeIntegral<uint16_t>()
            );
            const auto frame =
                encodePanelFrame(bLed, bl, kTestWidth, kTestHeight, px);
            stream.insert(stream.end(), frame.begin(), frame.end());
        }
    }
    // End on stray bytes, then a whole frame.
    const auto tailNoise =
        fdp.ConsumeBytes<uint8_t>(fdp.ConsumeIntegralInRange<size_t>(0U, 24U));
    stream.insert(stream.end(), tailNoise.begin(), tailNoise.end());

    const bool bTailLed = fdp.ConsumeBool();
    const auto tailBl   = fdp.ConsumeIntegralInRange<uint8_t>(0U, 100U);
    std::vector<uint16_t> tailPx(
        static_cast<size_t>(kTestWidth) * kTestHeight, 0U
    );
    for (uint16_t &pxVal : tailPx)
    {
        pxVal = fdp.ConsumeIntegral<uint16_t>();
    }
    const auto tailBytes =
        encodePanelFrame(bTailLed, tailBl, kTestWidth, kTestHeight, tailPx);
    stream.insert(stream.end(), tailBytes.begin(), tailBytes.end());

    FrameStreamParser       parserA(kTestWidth, kTestHeight);
    std::vector<PanelFrame> framesA;
    for (const uint8_t b : stream)
    {
        parserA.feed(
            &b, 1U, [&](const PanelFrame &f) { framesA.push_back(f); }
        );
    }

    FrameStreamParser       parserB(kTestWidth, kTestHeight);
    std::vector<PanelFrame> framesB;
    size_t                  pos = 0U;
    while (pos < stream.size())
    {
        const auto chunk = fdp.ConsumeIntegralInRange<size_t>(
            1U, std::min<size_t>(32U, stream.size() - pos)
        );
        parserB.feed(
            &stream[pos], chunk,
            [&](const PanelFrame &f) { framesB.push_back(f); }
        );
        pos += chunk;
    }

    if ((framesA.size() != framesB.size()) ||
        (parserA.framesDecoded() != framesA.size()) ||
        (parserB.framesDecoded() != framesB.size()))
    {
        std::abort();
    }
    for (size_t i = 0U; i < framesA.size(); ++i)
    {
        if (!equalFrames(framesA[i], framesB[i]))
        {
            std::abort();
        }
    }
    if (!std::ranges::equal(framesA, framesInWholeStream(stream), equalFrames))
    {
        std::abort();
    }
}

void
testCliAndUsbHostState
(
    FuzzedDataProvider &fdp
)
{
    // parseUsbHostState: leaves out untouched when returning false.
    {
        const std::string line = fdp.ConsumeRandomLengthString(128U);
        UsbHostState      st{
            .bConnected  = true,
            .bConfigured = true,
            .bDtr        = false,
            .bSuspended  = true,
        };
        const UsbHostState before = st;
        if (!embr::sim::parseUsbHostState(line, st))
        {
            if ((st.bConnected != before.bConnected) ||
                (st.bConfigured != before.bConfigured) ||
                (st.bDtr != before.bDtr) ||
                (st.bSuspended != before.bSuspended))
            {
                std::abort();
            }
        }
    }

    // parseTimedArg + wrapPanelText.
    {
        const std::string arg = fdp.ConsumeRandomLengthString(64U);
        std::string       what;
        uint32_t          atMs = 0U;
        if (embr::sim::parseTimedArg(arg, what, atMs, fdp.ConsumeBool()))
        {
            const size_t at = arg.rfind('@');
            if ((at == std::string::npos) || (what != arg.substr(0U, at)))
            {
                std::abort();
            }
        }

        const std::string text = fdp.ConsumeRandomLengthString(160U);
        const auto   maxChars  = fdp.ConsumeIntegralInRange<size_t>(0U, 40U);
        const auto   maxLines  = fdp.ConsumeIntegralInRange<size_t>(0U, 6U);
        const auto   lines = embr::sim::wrapPanelText(text, maxChars, maxLines);
        const size_t effChars = std::max<size_t>(1U, maxChars);
        if ((maxLines > 0U) && (lines.size() > maxLines))
        {
            std::abort();
        }
        for (const auto &l : lines)
        {
            if (l.size() > effChars)
            {
                std::abort();
            }
        }
    }

    // parsePanelSimOptions.
    {
        std::vector<std::string> storage;
        storage.emplace_back("panel_sim");
        const auto nArgs = fdp.ConsumeIntegralInRange<size_t>(0U, 8U);
        for (size_t i = 0U; i < nArgs; ++i)
        {
            static constexpr const char *kFlags[] = {
                "--host",       "--port",  "--usb-port", "--usb-data-port",
                "--packages",   "--press", "--snapshot", "--caption",
                "--quit-after", "--extra",
            };
            storage.emplace_back(fdp.PickValueInArray(kFlags));
            storage.emplace_back(fdp.ConsumeRandomLengthString(24U));
        }
        std::vector<const char *> argv;
        argv.reserve(storage.size());
        for (const auto &s : storage)
        {
            argv.push_back(s.c_str());
        }
        PanelSimOptions opts;
        std::string     error;
        const bool      bOk = embr::sim::parsePanelSimOptions(
            static_cast<int>(argv.size()), argv.data(), opts, error
        );
        if (!bOk && error.empty())
        {
            std::abort();
        }
        if (bOk && !error.empty())
        {
            std::abort();
        }
    }
}

void
testKnobController
(
    FuzzedDataProvider &fdp
)
{
    KnobWidget k1{
        .id                    = 1U,
        .cx                    = 100,
        .cy                    = 100,
        .radius                = 42,
        .title                 = "K1",
        .subtitle              = "",
        .wheelSign             = 1,
        .dragSign              = -1,
        .rightClickLongPressMs = 850U,
    };
    KnobWidget k2{
        .id                    = 2U,
        .cx                    = 250,
        .cy                    = 100,
        .radius                = 42,
        .title                 = "K2",
        .subtitle              = "",
        .wheelSign             = 1,
        .dragSign              = -1,
        .rightClickLongPressMs = 850U,
    };

    KnobController            kc({k1, k2});
    uint32_t                  nowMs = 0U;
    std::map<uint8_t, int8_t> lastBtnState;

    const auto recordCmds = [&](const std::vector<PanelCommand> &cmds)
    {
        for (const auto &c : cmds)
        {
            if (c.kind == PanelCommand::Kind::Button)
            {
                lastBtnState[c.id] = c.value;
            }
        }
    };

    static constexpr std::array<int, 3> kMouseX = {100, 250, 0};
    const auto ops = fdp.ConsumeIntegralInRange<size_t>(0U, 40U);
    for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
    {
        const auto op  = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
        const int  mx  = kMouseX[fdp.ConsumeIntegralInRange<size_t>(0U, 2U)];
        const int  my  = fdp.ConsumeIntegralInRange<int>(60, 140);
        nowMs         += fdp.ConsumeIntegralInRange<uint32_t>(0U, 500U);

        switch (op)
        {
            case 0U:
                recordCmds(kc.onMouseDown(
                    mx, my, fdp.ConsumeBool(), fdp.ConsumeBool(), nowMs
                ));
                break;
            case 1U: recordCmds(kc.onMouseMove(my)); break;
            case 2U: recordCmds(kc.onMouseUp(fdp.ConsumeBool())); break;
            case 3U:
                recordCmds(kc.onMouseWheel(
                    mx, my, fdp.ConsumeIntegralInRange<int>(-3, 3)
                ));
                break;
            case 4U: recordCmds(kc.tick(nowMs)); break;
            default: break;
        }
    }

    // Release mouse and advance time past any pending hold: every pressed
    // button must receive its release.
    recordCmds(kc.onMouseUp(true));
    nowMs += 2000U;
    recordCmds(kc.tick(nowMs));

    if (kc.isTimedHoldActive())
    {
        std::abort();
    }
    for (const auto &k : kc.knobs())
    {
        if (k.bPressed)
        {
            std::abort();
        }
        const auto it = lastBtnState.find(k.id);
        if ((it != lastBtnState.end()) && (it->second != 0))
        {
            std::abort();
        }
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
    testFrameHeaderAndStream(fdp);
    testCliAndUsbHostState(fdp);
    testKnobController(fdp);
    return 0;
}
