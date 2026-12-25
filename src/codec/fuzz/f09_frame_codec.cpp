/**
 * @file f09_frame_codec.cpp
 * @brief F-09 fuzzer: COBS encode/decode and streaming frame decoder.
 */

/* ==== Library Includes ==================================================== */
#include <embr/codec/cobs.h>
#include <embr/codec/frame.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace
{

constexpr uint8_t kEncCanary    = 0xA5U;
constexpr uint8_t kDecCanary    = 0x5AU;
constexpr size_t  kCanaryMargin = 16U;

/** @brief Independent CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). */
uint16_t
oracleCrc16
(
    const uint8_t *pData,
    size_t         len
)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0U; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(static_cast<uint32_t>(pData[i]) << 8U);
        for (int bit = 0; bit < 8; ++bit)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = static_cast<uint16_t>(
                    (static_cast<uint32_t>(crc) << 1U) ^ 0x1021U
                );
            }
            else
            {
                crc = static_cast<uint16_t>(static_cast<uint32_t>(crc) << 1U);
            }
        }
    }
    return crc;
}

/** @brief Independent COBS decoder. */
bool
oracleCobsDecode
(
    const uint8_t        *pIn,
    size_t                inLen,
    std::vector<uint8_t> &out,
    size_t                outCap
)
{
    out.clear();
    if (inLen == 0U)
    {
        return false;
    }
    size_t pos = 0U;
    while (pos < inLen)
    {
        const uint8_t code = pIn[pos++];
        if (code == 0U)
        {
            return false;
        }
        const size_t dataLen = static_cast<size_t>(code) - 1U;
        if (dataLen > (inLen - pos))
        {
            return false;
        }
        for (size_t i = 0U; i < dataLen; ++i)
        {
            const uint8_t b = pIn[pos++];
            if ((b == 0U) || (out.size() >= outCap))
            {
                return false;
            }
            out.push_back(b);
        }
        if ((code < 0xFFU) && (pos < inLen))
        {
            if (out.size() >= outCap)
            {
                return false;
            }
            out.push_back(0U);
        }
    }
    return true;
}

/** @brief Independent COBS encoder (produces output without trailing 0x00). */
std::vector<uint8_t>
oracleCobsEncode
(
    const std::vector<uint8_t> &raw
)
{
    std::vector<uint8_t> out(1U, 1U);
    size_t               codePos = 0U;
    uint8_t              code    = 1U;
    for (const uint8_t b : raw)
    {
        if (b == 0U)
        {
            out[codePos] = code;
            codePos      = out.size();
            out.push_back(1U);
            code = 1U;
        }
        else
        {
            out.push_back(b);
            ++code;
            if (code == 0xFFU)
            {
                out[codePos] = code;
                codePos      = out.size();
                out.push_back(1U);
                code = 1U;
            }
        }
    }
    out[codePos] = code;
    return out;
}

/** @brief Independent frame encoder: COBS(packet || CRC16 LE) || 0x00. */
std::vector<uint8_t>
oracleFrameEncode
(
    const std::vector<uint8_t> &packet
)
{
    std::vector<uint8_t> body = packet;
    const uint16_t       crc  = oracleCrc16(packet.data(), packet.size());
    body.push_back(static_cast<uint8_t>(crc & 0xFFU));
    body.push_back(static_cast<uint8_t>(crc >> 8U));
    std::vector<uint8_t> framed = oracleCobsEncode(body);
    framed.push_back(0x00U);
    return framed;
}

void
checkCanaries
(
    const std::vector<uint8_t> &buf,
    size_t                      cap,
    uint8_t                     canary
)
{
    for (size_t i = cap; i < buf.size(); ++i)
    {
        if (buf[i] != canary)
        {
            std::abort();
        }
    }
}

void
onPacket
(
    const uint8_t *pPacket,
    size_t         packetLen,
    void          *pUserData
)
{
    auto *pPackets =
        static_cast<std::vector<std::vector<uint8_t>> *>(pUserData);
    pPackets->emplace_back(pPacket, pPacket + packetLen);
}

void
testCobsRoundTrip
(
    FuzzedDataProvider &fdp
)
{
    const auto   rawLen = fdp.ConsumeIntegralInRange<size_t>(0U, 600U);
    const auto   raw    = fdp.ConsumeBytes<uint8_t>(rawLen);
    const size_t maxEnc = EMBR_COBS_MAX_ENCODED_SIZE(raw.size());
    const auto   encCap = fdp.ConsumeIntegralInRange<size_t>(0U, maxEnc + 8U);
    const auto decCap = fdp.ConsumeIntegralInRange<size_t>(0U, raw.size() + 8U);

    std::vector<uint8_t> encBuf(encCap + kCanaryMargin, kEncCanary);
    size_t               encLen = 0U;
    const bool           encOk  = embrCobsEncode(
        raw.empty() ? nullptr : raw.data(), raw.size(),
        (encCap == 0U) ? nullptr : encBuf.data(), encCap, &encLen
    );
    checkCanaries(encBuf, encCap, kEncCanary);

    if ((encCap >= maxEnc) && !encOk)
    {
        std::abort();
    }
    if (!encOk)
    {
        return;
    }
    if ((encLen == 0U) || (encLen > encCap))
    {
        std::abort();
    }
    if (std::find(
            encBuf.begin(),
            encBuf.begin() + static_cast<std::ptrdiff_t>(encLen), 0x00U
        ) != (encBuf.begin() + static_cast<std::ptrdiff_t>(encLen)))
    {
        std::abort();
    }

    std::vector<uint8_t> refDec;
    if (!oracleCobsDecode(encBuf.data(), encLen, refDec, raw.size()) ||
        (refDec != raw))
    {
        std::abort();
    }

    std::vector<uint8_t> decBuf(decCap + kCanaryMargin, kDecCanary);
    size_t               decLen = 0U;
    const bool           decOk  = embrCobsDecode(
        encBuf.data(), encLen, (decCap == 0U) ? nullptr : decBuf.data(), decCap,
        &decLen
    );
    checkCanaries(decBuf, decCap, kDecCanary);
    if (decCap >= raw.size())
    {
        if (!decOk || (decLen != raw.size()) ||
            !std::equal(raw.begin(), raw.end(), decBuf.begin()))
        {
            std::abort();
        }
    }
    else if (decOk)
    {
        std::abort();
    }
}

void
testCobsArbitraryDecode
(
    FuzzedDataProvider &fdp
)
{
    const auto cobsLen = fdp.ConsumeIntegralInRange<size_t>(0U, 600U);
    const auto cobsIn  = fdp.ConsumeBytes<uint8_t>(cobsLen);
    const auto decCap  = fdp.ConsumeIntegralInRange<size_t>(0U, 600U);

    std::vector<uint8_t> decBuf(decCap + kCanaryMargin, kDecCanary);
    size_t               decLen = 0U;
    const bool           decOk  = embrCobsDecode(
        cobsIn.empty() ? nullptr : cobsIn.data(), cobsIn.size(),
        (decCap == 0U) ? nullptr : decBuf.data(), decCap, &decLen
    );
    checkCanaries(decBuf, decCap, kDecCanary);

    std::vector<uint8_t> refOut;
    const bool           refOk =
        oracleCobsDecode(cobsIn.data(), cobsIn.size(), refOut, decCap);
    if (decOk != refOk)
    {
        std::abort();
    }
    if (decOk && ((decLen != refOut.size()) || (decLen > decCap) ||
                  !std::equal(refOut.begin(), refOut.end(), decBuf.begin())))
    {
        std::abort();
    }
}

void
testFrameStream
(
    FuzzedDataProvider &fdp
)
{
    const auto maxPacket = fdp.ConsumeIntegralInRange<size_t>(4U, 300U);
    const auto minPacketLen =
        fdp.ConsumeIntegralInRange<size_t>(1U, std::min<size_t>(8U, maxPacket));
    const size_t cap = EMBR_FRAME_MAX_ENCODED_SIZE(maxPacket);

    std::vector<uint8_t> stream;
    const auto           segments = fdp.ConsumeIntegralInRange<size_t>(0U, 6U);
    for (size_t s = 0U; s < segments; ++s)
    {
        if (fdp.ConsumeBool())
        {
            const auto pktLen =
                fdp.ConsumeIntegralInRange<size_t>(1U, maxPacket + 16U);
            const auto pkt    = fdp.ConsumeBytes<uint8_t>(pktLen);
            auto       framed = oracleFrameEncode(pkt);
            if (fdp.ConsumeBool() && !framed.empty())
            {
                const auto idx =
                    fdp.ConsumeIntegralInRange<size_t>(0U, framed.size() - 1U);
                framed[idx] ^= fdp.ConsumeIntegralInRange<uint8_t>(1U, 0xFFU);
            }
            stream.insert(stream.end(), framed.begin(), framed.end());
        }
        else
        {
            const auto junkLen = fdp.ConsumeIntegralInRange<size_t>(0U, 128U);
            const auto junk    = fdp.ConsumeBytes<uint8_t>(junkLen);
            stream.insert(stream.end(), junk.begin(), junk.end());
        }
    }

    stream.push_back(EMBR_FRAME_DELIMITER);
    const auto finalLen =
        fdp.ConsumeIntegralInRange<size_t>(minPacketLen, maxPacket);
    const auto           finalData = fdp.ConsumeBytes<uint8_t>(finalLen);
    std::vector<uint8_t> finalPkt(
        std::max(finalData.size(), minPacketLen), 0x42U
    );
    std::ranges::copy(finalData, finalPkt.begin());
    const auto finalFramed = oracleFrameEncode(finalPkt);
    stream.insert(stream.end(), finalFramed.begin(), finalFramed.end());

    std::vector<uint8_t>              bufA(cap);
    embrFrameDecoder_t                decA{};
    std::vector<std::vector<uint8_t>> pktsA;
    embrFrameDecoderInit(&decA, bufA.data(), bufA.size(), minPacketLen);
    for (const uint8_t b : stream)
    {
        embrFrameDecoderFeed(&decA, &b, 1U, onPacket, &pktsA);
    }

    std::vector<uint8_t>              bufB(cap);
    embrFrameDecoder_t                decB{};
    std::vector<std::vector<uint8_t>> pktsB;
    embrFrameDecoderInit(&decB, bufB.data(), bufB.size(), minPacketLen);
    size_t pos = 0U;
    while (pos < stream.size())
    {
        const auto chunk = fdp.ConsumeIntegralInRange<size_t>(
            0U, std::min<size_t>(64U, stream.size() - pos)
        );
        embrFrameDecoderFeed(&decB, &stream[pos], chunk, onPacket, &pktsB);
        pos += chunk;
        if ((chunk == 0U) && (fdp.remaining_bytes() == 0U))
        {
            embrFrameDecoderFeed(
                &decB, &stream[pos], stream.size() - pos, onPacket, &pktsB
            );
            break;
        }
    }

    if ((pktsA != pktsB) || (decA.framesOk != decB.framesOk) ||
        (decA.crcErrors != decB.crcErrors) ||
        (decA.cobsErrors != decB.cobsErrors) ||
        (decA.lengthErrors != decB.lengthErrors) ||
        (decA.overflowErrors != decB.overflowErrors))
    {
        std::abort();
    }
    if (pktsA.empty() || (pktsA.back() != finalPkt))
    {
        std::abort();
    }

    for (const auto &pkt : pktsA)
    {
        if ((pkt.size() < minPacketLen) ||
            ((pkt.size() + EMBR_FRAME_CRC_SIZE) >= cap))
        {
            std::abort();
        }
        std::vector<uint8_t> reEnc(EMBR_FRAME_MAX_ENCODED_SIZE(pkt.size()));
        size_t               reEncLen = 0U;
        if (!embrFrameEncode(
                pkt.data(), pkt.size(), reEnc.data(), reEnc.size(), &reEncLen
            ))
        {
            std::abort();
        }
        reEnc.resize(reEncLen);
        if (reEnc != oracleFrameEncode(pkt))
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
    testCobsRoundTrip(fdp);
    testCobsArbitraryDecode(fdp);
    testFrameStream(fdp);
    return 0;
}
