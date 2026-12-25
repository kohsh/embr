/**
 * @file BootFrameOracle.h
 * @brief Independent CRC-16, COBS, and bootloader frame encoding/decoding
 *        oracles shared by Embr Boot fuzz targets.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_protocol.h>

/* ==== Standard Library Includes =========================================== */
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

namespace embr::boot::fuzz
{

struct OracleBootFrame
{
    uint8_t              type  = 0U;
    uint8_t              seq   = 0U;
    uint8_t              flags = 0U;
    std::vector<uint8_t> payload;

    friend bool
    operator==(const OracleBootFrame &, const OracleBootFrame &) = default;
};

inline uint16_t
oracleReadU16(
    const uint8_t *pData
)
{
    return static_cast<uint16_t>(
        static_cast<uint32_t>(pData[0]) |
        (static_cast<uint32_t>(pData[1]) << 8U)
    );
}

inline uint32_t
oracleReadU32(
    const uint8_t *pData
)
{
    return static_cast<uint32_t>(pData[0]) |
           (static_cast<uint32_t>(pData[1]) << 8U) |
           (static_cast<uint32_t>(pData[2]) << 16U) |
           (static_cast<uint32_t>(pData[3]) << 24U);
}

inline void
oracleWriteU16(
    uint8_t *pData,
    uint16_t value
)
{
    pData[0] = static_cast<uint8_t>(value & 0xFFU);
    pData[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
}

inline void
oracleWriteU32(
    uint8_t *pData,
    uint32_t value
)
{
    pData[0] = static_cast<uint8_t>(value & 0xFFU);
    pData[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
    pData[2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
    pData[3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);
}

/** @brief Independent CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF). */
inline uint16_t
oracleCrc16(
    const uint8_t *pData,
    size_t         len
)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0U; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(pData[i]) << 8U;
        for (int bit = 0; bit < 8; ++bit)
        {
            if ((crc & 0x8000U) != 0U)
            {
                crc = static_cast<uint16_t>((crc << 1U) ^ 0x1021U);
            }
            else
            {
                crc = static_cast<uint16_t>(crc << 1U);
            }
        }
    }
    return crc;
}

inline std::vector<uint8_t>
oracleCobsEncode(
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

inline bool
oracleCobsDecode(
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

inline std::vector<uint8_t>
oracleBootFrameEncodeRaw(
    uint8_t                     type,
    uint8_t                     seq,
    uint8_t                     flags,
    uint16_t                    declaredLen,
    const std::vector<uint8_t> &bodyPayload
)
{
    std::vector<uint8_t> raw(EMBR_BOOT_HEADER_SIZE + bodyPayload.size() + 2U);
    raw[0] = EMBR_BOOT_SYNC0;
    raw[1] = EMBR_BOOT_SYNC1;
    raw[2] = EMBR_BOOT_PROTOCOL_MAJOR;
    raw[3] = type;
    raw[4] = seq;
    raw[5] = flags;
    oracleWriteU16(&raw[6], declaredLen);
    if (!bodyPayload.empty())
    {
        std::memcpy(&raw[8], bodyPayload.data(), bodyPayload.size());
    }
    const size_t   crcOffset = EMBR_BOOT_HEADER_SIZE + bodyPayload.size();
    const uint16_t crc       = oracleCrc16(raw.data(), crcOffset);
    oracleWriteU16(&raw[crcOffset], crc);
    std::vector<uint8_t> framed = oracleCobsEncode(raw);
    framed.push_back(0x00U);
    return framed;
}

inline std::vector<uint8_t>
oracleBootFrameEncode(
    uint8_t                     type,
    uint8_t                     seq,
    const std::vector<uint8_t> &payload
)
{
    return oracleBootFrameEncodeRaw(
        type, seq, 0U, static_cast<uint16_t>(payload.size()), payload
    );
}

inline bool
oracleBootFrameDecode(
    const uint8_t   *pEncoded,
    size_t           encodedLen,
    OracleBootFrame &out
)
{
    std::vector<uint8_t> raw;
    if (!oracleCobsDecode(pEncoded, encodedLen, raw, EMBR_BOOT_MAX_RAW_FRAME))
    {
        return false;
    }
    if (raw.size() < (EMBR_BOOT_HEADER_SIZE + EMBR_BOOT_CRC_SIZE))
    {
        return false;
    }
    const size_t   bodyLen     = raw.size() - EMBR_BOOT_CRC_SIZE;
    const uint16_t expectedCrc = oracleReadU16(&raw[bodyLen]);
    if (oracleCrc16(raw.data(), bodyLen) != expectedCrc)
    {
        return false;
    }
    if ((raw[EMBR_BOOT_HDR_SYNC0] != EMBR_BOOT_SYNC0) ||
        (raw[EMBR_BOOT_HDR_SYNC1] != EMBR_BOOT_SYNC1) ||
        (raw[EMBR_BOOT_HDR_MAJOR] != EMBR_BOOT_PROTOCOL_MAJOR))
    {
        return false;
    }
    const uint16_t payloadLen = oracleReadU16(&raw[EMBR_BOOT_HDR_LEN]);
    if (((static_cast<size_t>(payloadLen) + EMBR_BOOT_HEADER_SIZE) !=
         bodyLen) ||
        (payloadLen > EMBR_BOOT_MAX_PAYLOAD))
    {
        return false;
    }
    out.type  = raw[EMBR_BOOT_HDR_TYPE];
    out.seq   = raw[EMBR_BOOT_HDR_SEQ];
    out.flags = raw[EMBR_BOOT_HDR_FLAGS];
    out.payload.assign(
        raw.begin() + EMBR_BOOT_HEADER_SIZE,
        raw.begin() + static_cast<std::ptrdiff_t>(bodyLen)
    );
    return true;
}

inline std::vector<OracleBootFrame>
drainBootResponses(
    std::deque<uint8_t> &queue
)
{
    std::vector<OracleBootFrame> frames;
    std::vector<uint8_t>         cur;
    while (!queue.empty())
    {
        const uint8_t b = queue.front();
        queue.pop_front();
        if (b == 0U)
        {
            if (!cur.empty())
            {
                OracleBootFrame frame;
                if (!oracleBootFrameDecode(cur.data(), cur.size(), frame))
                {
                    std::abort();
                }
                frames.push_back(std::move(frame));
                cur.clear();
            }
        }
        else
        {
            cur.push_back(b);
            if (cur.size() > EMBR_BOOT_MAX_ENCODED_FRAME)
            {
                std::abort();
            }
        }
    }
    if (!cur.empty())
    {
        std::abort();
    }
    return frames;
}

} // namespace embr::boot::fuzz
