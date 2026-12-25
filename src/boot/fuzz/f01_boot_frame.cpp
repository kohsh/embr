/**
 * @file f01_boot_frame.cpp
 * @brief F-01 fuzzer: bootloader protocol framing and streaming decoder.
 */

/* ==== Application Includes ================================================ */
#include "BootFrameOracle.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{

using embr::boot::fuzz::OracleBootFrame;
using embr::boot::fuzz::oracleBootFrameDecode;
using embr::boot::fuzz::oracleBootFrameEncode;
using embr::boot::fuzz::oracleBootFrameEncodeRaw;

constexpr uint8_t kEncCanary    = 0xA5U;
constexpr size_t  kCanaryMargin = 16U;

struct FrameCollector
{
    std::vector<OracleBootFrame> frames;

    static void onFrame(
        const embrBootFrame_t *pFrame,
        void                  *pUserData
    )
    {
        auto           *pSelf = static_cast<FrameCollector *>(pUserData);
        OracleBootFrame item;
        item.type  = pFrame->type;
        item.seq   = pFrame->seq;
        item.flags = pFrame->flags;
        if (pFrame->payloadLen > 0U)
        {
            item.payload.assign(
                pFrame->pPayload, pFrame->pPayload + pFrame->payloadLen
            );
        }
        pSelf->frames.push_back(std::move(item));
    }
};

void
oracleDecodeStream
(
    const std::vector<uint8_t>   &stream,
    std::vector<OracleBootFrame> &framesOut,
    uint32_t                     &okOut,
    uint32_t                     &droppedOut
)
{
    framesOut.clear();
    okOut      = 0U;
    droppedOut = 0U;

    std::vector<uint8_t> buf;
    bool                 bOverflow = false;
    for (const uint8_t byte : stream)
    {
        if (byte == 0U)
        {
            if (bOverflow)
            {
                ++droppedOut;
            }
            else if (!buf.empty())
            {
                OracleBootFrame decoded;
                if (oracleBootFrameDecode(buf.data(), buf.size(), decoded))
                {
                    ++okOut;
                    framesOut.push_back(std::move(decoded));
                }
                else
                {
                    ++droppedOut;
                }
            }
            buf.clear();
            bOverflow = false;
        }
        else if (bOverflow)
        {
            // Skip until the next delimiter.
        }
        else if (buf.size() >= EMBR_BOOT_MAX_ENCODED_FRAME)
        {
            bOverflow = true;
        }
        else
        {
            buf.push_back(byte);
        }
    }
}

void
verifyEncodeRoundTrip
(
    FuzzedDataProvider &fdp
)
{
    const auto type = fdp.ConsumeIntegral<uint8_t>();
    const auto seq  = fdp.ConsumeIntegral<uint8_t>();
    const auto payloadLen =
        fdp.ConsumeIntegralInRange<uint16_t>(0U, EMBR_BOOT_MAX_PAYLOAD + 16U);
    const auto payload   = fdp.ConsumeBytes<uint8_t>(payloadLen);
    const auto actualLen = static_cast<uint16_t>(payload.size());
    const auto outCap    = fdp.ConsumeIntegralInRange<size_t>(
        0U, EMBR_BOOT_MAX_ENCODED_FRAME + 16U
    );

    std::vector<uint8_t> out(outCap + kCanaryMargin, kEncCanary);
    size_t               outLen = 0U;
    const bool           bOk    = embrBootFrameEncode(
        type, seq, payload.empty() ? nullptr : payload.data(), actualLen,
        (outCap == 0U) ? nullptr : out.data(), outCap, &outLen
    );

    for (size_t i = outCap; i < out.size(); ++i)
    {
        if (out[i] != kEncCanary)
        {
            std::abort();
        }
    }

    if (actualLen > EMBR_BOOT_MAX_PAYLOAD)
    {
        if (bOk)
        {
            std::abort();
        }
        return;
    }

    const auto expected = oracleBootFrameEncode(type, seq, payload);
    if (outCap >= expected.size())
    {
        if (!bOk || (outLen != expected.size()) ||
            !std::equal(expected.begin(), expected.end(), out.begin()))
        {
            std::abort();
        }
    }
    else if (bOk)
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

    // 1. Direct embrBootFrameEncode check against independent encoder.
    verifyEncodeRoundTrip(fdp);

    // 2. Build a stream mixing raw bytes, valid frames, and structured mutations
    //    (including mismatched payloadLen with valid CRC-16).
    std::vector<uint8_t> stream;
    const auto           segments = fdp.ConsumeIntegralInRange<size_t>(0U, 6U);
    for (size_t s = 0U; s < segments; ++s)
    {
        const auto mode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
        if (mode == 0U)
        {
            const auto rawLen = fdp.ConsumeIntegralInRange<size_t>(0U, 128U);
            const auto raw    = fdp.ConsumeBytes<uint8_t>(rawLen);
            stream.insert(stream.end(), raw.begin(), raw.end());
        }
        else if (mode == 1U)
        {
            const auto type = fdp.ConsumeIntegral<uint8_t>();
            const auto seq  = fdp.ConsumeIntegral<uint8_t>();
            const auto len =
                fdp.ConsumeIntegralInRange<uint16_t>(0U, EMBR_BOOT_MAX_PAYLOAD);
            const auto payload = fdp.ConsumeBytes<uint8_t>(len);
            const auto framed  = oracleBootFrameEncode(type, seq, payload);
            stream.insert(stream.end(), framed.begin(), framed.end());
        }
        else
        {
            const auto type    = fdp.ConsumeIntegral<uint8_t>();
            const auto seq     = fdp.ConsumeIntegral<uint8_t>();
            const auto flags   = fdp.ConsumeIntegral<uint8_t>();
            const auto bodyLen = fdp.ConsumeIntegralInRange<uint16_t>(0U, 128U);
            const auto bodyPayload = fdp.ConsumeBytes<uint8_t>(bodyLen);
            const auto declaredLen = fdp.ConsumeIntegralInRange<uint16_t>(
                0U, EMBR_BOOT_MAX_PAYLOAD + 16U
            );
            auto framed = oracleBootFrameEncodeRaw(
                type, seq, flags, declaredLen, bodyPayload
            );
            if (fdp.ConsumeBool() && !framed.empty())
            {
                const auto idx =
                    fdp.ConsumeIntegralInRange<size_t>(0U, framed.size() - 1U);
                framed[idx] ^= fdp.ConsumeIntegralInRange<uint8_t>(1U, 0xFFU);
            }
            stream.insert(stream.end(), framed.begin(), framed.end());
        }
    }

    // Always append a delimiter followed by a valid frame.
    stream.push_back(0x00U);
    const auto tailType = fdp.ConsumeIntegral<uint8_t>();
    const auto tailSeq  = fdp.ConsumeIntegral<uint8_t>();
    const auto tailLen =
        fdp.ConsumeIntegralInRange<uint16_t>(0U, EMBR_BOOT_MAX_PAYLOAD);
    const auto tailPayload = fdp.ConsumeBytes<uint8_t>(tailLen);
    const auto tailFramed =
        oracleBootFrameEncode(tailType, tailSeq, tailPayload);
    const OracleBootFrame expectedTail = {
        .type    = tailType,
        .seq     = tailSeq,
        .flags   = 0U,
        .payload = tailPayload,
    };
    stream.insert(stream.end(), tailFramed.begin(), tailFramed.end());

    // 3. Feed byte-by-byte vs random chunks.
    FrameCollector    colA;
    embrBootDecoder_t decA{};
    embrBootDecoderInit(&decA);
    for (const uint8_t b : stream)
    {
        embrBootDecoderFeed(&decA, &b, 1U, &FrameCollector::onFrame, &colA);
    }

    FrameCollector    colB;
    embrBootDecoder_t decB{};
    embrBootDecoderInit(&decB);
    size_t pos = 0U;
    while (pos < stream.size())
    {
        const auto chunk = fdp.ConsumeIntegralInRange<size_t>(
            1U, std::min<size_t>(64U, stream.size() - pos)
        );
        embrBootDecoderFeed(
            &decB, &stream[pos], chunk, &FrameCollector::onFrame, &colB
        );
        pos += chunk;
    }

    if ((colA.frames != colB.frames) || (decA.framesOk != decB.framesOk) ||
        (decA.framesDropped != decB.framesDropped))
    {
        std::abort();
    }

    // 4. Independent stream oracle check.
    std::vector<OracleBootFrame> oracleFrames;
    uint32_t                     oracleOk      = 0U;
    uint32_t                     oracleDropped = 0U;
    oracleDecodeStream(stream, oracleFrames, oracleOk, oracleDropped);

    if ((colA.frames != oracleFrames) || (decA.framesOk != oracleOk) ||
        (decA.framesDropped != oracleDropped))
    {
        std::abort();
    }
    if (colA.frames.empty() || !(colA.frames.back() == expectedTail))
    {
        std::abort();
    }

    // 5. Re-encoding every delivered frame with flags==0 matches the wire frame.
    for (const auto &frame : colA.frames)
    {
        if (frame.flags == 0U)
        {
            std::vector<uint8_t> reEnc(EMBR_BOOT_MAX_ENCODED_FRAME);
            size_t               reLen = 0U;
            if (!embrBootFrameEncode(
                    frame.type, frame.seq,
                    frame.payload.empty() ? nullptr : frame.payload.data(),
                    static_cast<uint16_t>(frame.payload.size()), reEnc.data(),
                    reEnc.size(), &reLen
                ))
            {
                std::abort();
            }
            reEnc.resize(reLen);
            const auto oracleEnc =
                oracleBootFrameEncode(frame.type, frame.seq, frame.payload);
            if (reEnc != oracleEnc)
            {
                std::abort();
            }
        }
    }

    return 0;
}
