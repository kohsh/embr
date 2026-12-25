/**
 * @file f03_image_header.cpp
 * @brief F-03 fuzzer: 256-byte image header check, decode, and encode against
 *        an independent parser oracle.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/image/image_header.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

uint16_t
oracleReadU16
(
    const uint8_t *pData
)
{
    return static_cast<uint16_t>(
        static_cast<uint32_t>(pData[0]) |
        (static_cast<uint32_t>(pData[1]) << 8U)
    );
}

uint32_t
oracleReadU32
(
    const uint8_t *pData
)
{
    return static_cast<uint32_t>(pData[0]) |
           (static_cast<uint32_t>(pData[1]) << 8U) |
           (static_cast<uint32_t>(pData[2]) << 16U) |
           (static_cast<uint32_t>(pData[3]) << 24U);
}

void
oracleWriteU16
(
    uint8_t *pData,
    uint16_t value
)
{
    pData[0] = static_cast<uint8_t>(value & 0xFFU);
    pData[1] =
        static_cast<uint8_t>((static_cast<uint32_t>(value) >> 8U) & 0xFFU);
}

void
oracleWriteU32
(
    uint8_t *pData,
    uint32_t value
)
{
    pData[0] = static_cast<uint8_t>(value & 0xFFU);
    pData[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
    pData[2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
    pData[3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);
}

uint32_t
oracleHeaderCrc32
(
    const uint8_t *pRaw
)
{
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 4U; i < 252U; i += 4U)
    {
        crc ^= oracleReadU32(&pRaw[i]);
        for (int bit = 0; bit < 32; ++bit)
        {
            if ((crc & 0x80000000UL) != 0U)
            {
                crc = (crc << 1U) ^ 0x04C11DB7UL;
            }
            else
            {
                crc <<= 1U;
            }
        }
    }
    return crc;
}

embrBootImageHeaderVerdict_t
oracleCheckHeader
(
    const uint8_t                pRaw[EMBR_BOOT_IMAGE_HEADER_SIZE],
    const embrBootImageLimits_t &limits,
    bool                         bRequireMagic
)
{
    if (bRequireMagic && (oracleReadU32(&pRaw[0]) != EMBR_BOOT_IMAGE_MAGIC))
    {
        return EMBR_BOOT_IMAGE_HEADER_BAD_MAGIC;
    }
    if (oracleReadU32(&pRaw[252]) != oracleHeaderCrc32(pRaw))
    {
        return EMBR_BOOT_IMAGE_HEADER_BAD_CRC;
    }
    if (oracleReadU16(&pRaw[4]) != 1U)
    {
        return EMBR_BOOT_IMAGE_HEADER_BAD_VERSION;
    }
    if (oracleReadU16(&pRaw[6]) != 256U)
    {
        return EMBR_BOOT_IMAGE_HEADER_BAD_SIZE;
    }
    if (oracleReadU32(&pRaw[8]) != limits.boardId)
    {
        return EMBR_BOOT_IMAGE_HEADER_WRONG_BOARD;
    }
    if (oracleReadU32(&pRaw[12]) != limits.loadAddress)
    {
        return EMBR_BOOT_IMAGE_HEADER_BAD_LOAD_ADDRESS;
    }
    const uint32_t bodySize = oracleReadU32(&pRaw[16]);
    if (bodySize == 0U)
    {
        return EMBR_BOOT_IMAGE_HEADER_BODY_EMPTY;
    }
    if (bodySize > limits.maxBodySize)
    {
        return EMBR_BOOT_IMAGE_HEADER_BODY_TOO_LARGE;
    }
    if ((bodySize % 4U) != 0U)
    {
        return EMBR_BOOT_IMAGE_HEADER_BODY_UNALIGNED;
    }
    if (oracleReadU16(&pRaw[64]) > limits.protocolMinor)
    {
        return EMBR_BOOT_IMAGE_HEADER_NEEDS_NEWER_BOOTLOADER;
    }
    const uint16_t sigScheme = oracleReadU16(&pRaw[128]);
    if ((sigScheme != EMBR_BOOT_IMAGE_SIG_NONE) &&
        (sigScheme != EMBR_BOOT_IMAGE_SIG_ED25519))
    {
        return EMBR_BOOT_IMAGE_HEADER_UNKNOWN_SIGNATURE_SCHEME;
    }
    return EMBR_BOOT_IMAGE_HEADER_OK;
}

void
verifyRoundTripAndFields
(
    const std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> &raw
)
{
    embrBootImageHeader_t hdr{};
    embrBootImageHeaderDecode(raw.data(), &hdr);

    if ((hdr.headerVersion != oracleReadU16(&raw[4])) ||
        (hdr.headerSize != oracleReadU16(&raw[6])) ||
        (hdr.boardId != oracleReadU32(&raw[8])) ||
        (hdr.loadAddress != oracleReadU32(&raw[12])) ||
        (hdr.bodySize != oracleReadU32(&raw[16])) ||
        (hdr.bodyCrc != oracleReadU32(&raw[20])) ||
        (std::memcmp(hdr.bodyHash, &raw[24], 32U) != 0) ||
        (hdr.version != oracleReadU32(&raw[56])) ||
        (hdr.securityCounter != oracleReadU32(&raw[60])) ||
        (hdr.minProtocolMinor != oracleReadU16(&raw[64])) ||
        (hdr.flags != oracleReadU16(&raw[66])) ||
        (std::memcmp(hdr.gitSha, &raw[68], 20U) != 0) ||
        (hdr.signatureScheme != oracleReadU16(&raw[128])) ||
        (hdr.keyId != raw[130]) ||
        (std::memcmp(hdr.signature, &raw[132], 64U) != 0) ||
        (hdr.headerCrc != oracleReadU32(&raw[252])))
    {
        std::abort();
    }

    // Normalize magic and reserved bytes (which the encoder writes as 0xFF),
    // then verify decode -> encode is the identity.
    auto norm = raw;
    oracleWriteU32(norm.data(), EMBR_BOOT_IMAGE_MAGIC);
    std::memset(&norm[88], 0xFF, 40U);
    norm[131] = 0xFFU;
    std::memset(&norm[196], 0xFF, 56U);

    embrBootImageHeader_t normHdr{};
    embrBootImageHeaderDecode(norm.data(), &normHdr);
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> reencoded{};
    embrBootImageHeaderEncode(&normHdr, reencoded.data());
    if (reencoded != norm)
    {
        std::abort();
    }

    // Also verify encode -> decode preserves all fields.
    embrBootImageHeader_t redecoded{};
    embrBootImageHeaderDecode(reencoded.data(), &redecoded);
    if ((redecoded.headerVersion != normHdr.headerVersion) ||
        (redecoded.headerSize != normHdr.headerSize) ||
        (redecoded.boardId != normHdr.boardId) ||
        (redecoded.loadAddress != normHdr.loadAddress) ||
        (redecoded.bodySize != normHdr.bodySize) ||
        (redecoded.bodyCrc != normHdr.bodyCrc) ||
        (redecoded.version != normHdr.version) ||
        (redecoded.securityCounter != normHdr.securityCounter) ||
        (redecoded.minProtocolMinor != normHdr.minProtocolMinor) ||
        (redecoded.flags != normHdr.flags) ||
        (redecoded.signatureScheme != normHdr.signatureScheme) ||
        (redecoded.keyId != normHdr.keyId) ||
        (redecoded.headerCrc != normHdr.headerCrc))
    {
        std::abort();
    }
}

/** @brief A header that is good in every field, but for one that may lie at its
 *         limit or just past it. */
void
fillHeaderAtLimits
(
    FuzzedDataProvider                               &fdp,
    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> &raw,
    embrBootImageLimits_t                            &limits
)
{
    limits.maxBodySize   = 0x1000U;
    limits.protocolMinor = 5U;
    oracleWriteU32(raw.data(), EMBR_BOOT_IMAGE_MAGIC);
    oracleWriteU16(&raw[4], EMBR_BOOT_IMAGE_HEADER_VERSION);
    oracleWriteU16(&raw[6], EMBR_BOOT_IMAGE_HEADER_SIZE);
    oracleWriteU32(&raw[8], limits.boardId);
    oracleWriteU32(&raw[12], limits.loadAddress);
    oracleWriteU32(&raw[16], limits.maxBodySize);
    oracleWriteU16(&raw[64], limits.protocolMinor);
    oracleWriteU16(&raw[128], EMBR_BOOT_IMAGE_SIG_ED25519);
    const auto step =
        static_cast<uint32_t>(fdp.ConsumeIntegralInRange<uint8_t>(0U, 5U));
    switch (fdp.ConsumeIntegralInRange<uint8_t>(0U, 7U))
    {
        case 0U: oracleWriteU16(&raw[4], static_cast<uint16_t>(step)); break;
        case 1U:
            oracleWriteU16(&raw[6], static_cast<uint16_t>(254U + step));
            break;
        case 2U: oracleWriteU32(&raw[8], limits.boardId + step); break;
        case 3U: oracleWriteU32(&raw[12], limits.loadAddress + step); break;
        case 4U: oracleWriteU32(&raw[16], step); break;
        case 5U:
            oracleWriteU32(&raw[16], (limits.maxBodySize - 4U) + (step * 2U));
            break;
        case 6U:
            oracleWriteU16(&raw[64], static_cast<uint16_t>(4U + step));
            break;
        default: oracleWriteU16(&raw[128], static_cast<uint16_t>(step)); break;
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

    embrBootImageLimits_t limits{};
    limits.boardId           = fdp.ConsumeIntegral<uint32_t>();
    limits.loadAddress       = fdp.ConsumeIntegral<uint32_t>();
    limits.maxBodySize       = fdp.ConsumeIntegral<uint32_t>();
    limits.protocolMinor     = fdp.ConsumeIntegral<uint16_t>();
    const bool bRequireMagic = fdp.ConsumeBool();
    const bool bReseal       = fdp.ConsumeBool();
    const bool bSeedFields   = fdp.ConsumeBool();

    std::array<uint8_t, EMBR_BOOT_IMAGE_HEADER_SIZE> raw{};
    raw.fill(0xFFU);
    const auto bytes = fdp.ConsumeBytes<uint8_t>(raw.size());
    if (!bytes.empty())
    {
        std::memcpy(raw.data(), bytes.data(), bytes.size());
    }

    if (bSeedFields)
    {
        if (fdp.ConsumeBool())
        {
            oracleWriteU32(raw.data(), EMBR_BOOT_IMAGE_MAGIC);
        }
        if (fdp.ConsumeBool())
        {
            oracleWriteU16(&raw[4], EMBR_BOOT_IMAGE_HEADER_VERSION);
        }
        if (fdp.ConsumeBool())
        {
            oracleWriteU16(&raw[6], EMBR_BOOT_IMAGE_HEADER_SIZE);
        }
        if (fdp.ConsumeBool())
        {
            oracleWriteU32(&raw[8], limits.boardId);
        }
        if (fdp.ConsumeBool())
        {
            oracleWriteU32(&raw[12], limits.loadAddress);
        }
    }

    const bool bAtLimits = fdp.ConsumeBool();
    if (bAtLimits)
    {
        fillHeaderAtLimits(fdp, raw, limits);
    }

    if (bReseal || bAtLimits)
    {
        embrBootImageHeaderSeal(raw.data());
        if (embrBootImageHeaderComputeCrc(raw.data()) !=
            oracleHeaderCrc32(raw.data()))
        {
            std::abort();
        }
    }

    const auto got =
        embrBootImageHeaderCheck(raw.data(), &limits, bRequireMagic);
    const auto want = oracleCheckHeader(raw.data(), limits, bRequireMagic);
    if (got != want)
    {
        std::abort();
    }

    verifyRoundTripAndFields(raw);
    return 0;
}
