/**
 * @file f06_package.cpp
 * @brief F-06 fuzzer: `Package::parse()`, `bytes()` round-trip, and Ed25519
 *        signature rejection.
 */

/* ==== Application Includes ================================================ */
#include "BootFuzzCommon.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/image/image_header.h>
#include <embr/boot/update/Package.h>
#include <embr/boot/update/PackageBuilder.h>
#include <fuzzer/FuzzedDataProvider.h>
#include <monocypher-ed25519.h>
#include <monocypher.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

using embr::boot::Package;
using embr::boot::PackageError;
using embr::boot::fuzz::oracleCheckImageHeader;
using embr::boot::fuzz::oracleCrc32;
using embr::boot::fuzz::oracleReadU16;
using embr::boot::fuzz::oracleReadU32;
using embr::boot::fuzz::oracleWriteU16;
using embr::boot::fuzz::oracleWriteU32;
using embr::boot::test::TestKey;

const TestKey &
signingKeyA()
{
    static const TestKey kKey(0x11U);
    return kKey;
}

const TestKey &
signingKeyB()
{
    static const TestKey kKey(0x77U);
    return kKey;
}

bool
oracleCheckPackage
(
    const std::vector<uint8_t> &bytes
)
{
    if (bytes.size() < EMBR_BOOT_IMAGE_HEADER_SIZE)
    {
        return false;
    }
    const size_t bodyLen = bytes.size() - EMBR_BOOT_IMAGE_HEADER_SIZE;
    if (bodyLen > UINT32_MAX)
    {
        return false;
    }
    const uint32_t boardId =
        oracleReadU32(&bytes[EMBR_BOOT_IMAGE_OFF_BOARD_ID]);
    const uint32_t loadAddr =
        oracleReadU32(&bytes[EMBR_BOOT_IMAGE_OFF_LOAD_ADDRESS]);
    if (!oracleCheckImageHeader(
            bytes.data(), boardId, loadAddr, static_cast<uint32_t>(bodyLen),
            0xFFFFU, true
        ))
    {
        return false;
    }
    const uint32_t hdrBodySize =
        oracleReadU32(&bytes[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]);
    if (hdrBodySize != bodyLen)
    {
        return false;
    }
    const uint32_t bodyCrc =
        oracleCrc32(&bytes[EMBR_BOOT_IMAGE_HEADER_SIZE], bodyLen);
    if (bodyCrc != oracleReadU32(&bytes[EMBR_BOOT_IMAGE_OFF_BODY_CRC]))
    {
        return false;
    }
    std::array<uint8_t, 64U> fullHash{};
    crypto_sha512(
        fullHash.data(), &bytes[EMBR_BOOT_IMAGE_HEADER_SIZE], bodyLen
    );
    return std::memcmp(
               fullHash.data(), &bytes[EMBR_BOOT_IMAGE_OFF_BODY_HASH], 32U
           ) == 0;
}

bool
oracleEd25519Verify
(
    const std::vector<uint8_t> &bytes,
    const Package::PublicKey   &pub
)
{
    if ((bytes.size() < EMBR_BOOT_IMAGE_HEADER_SIZE) ||
        (oracleReadU16(&bytes[EMBR_BOOT_IMAGE_OFF_SIGNATURE_SCHEME]) !=
         EMBR_BOOT_IMAGE_SIG_ED25519))
    {
        return false;
    }
    return crypto_ed25519_check(
               &bytes[EMBR_BOOT_IMAGE_OFF_SIGNATURE], pub.data(),
               &bytes[EMBR_BOOT_IMAGE_SIGNED_BEGIN],
               EMBR_BOOT_IMAGE_SIGNED_END - EMBR_BOOT_IMAGE_SIGNED_BEGIN
           ) == 0;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    const auto           mode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U);
    std::vector<uint8_t> input;
    bool                 bExpectSignedByA = false;

    if (mode == 0U)
    {
        // Completely raw bytes.
        input = fdp.ConsumeRemainingBytes<uint8_t>();
    }
    else if (mode == 1U)
    {
        // Raw bytes with a valid header CRC when long enough.
        input = fdp.ConsumeRemainingBytes<uint8_t>();
        if (input.size() >= EMBR_BOOT_IMAGE_HEADER_SIZE)
        {
            embrBootImageHeaderSeal(input.data());
        }
    }
    else
    {
        // Structured package, optionally signed by A or corrupted.
        const size_t bodySize =
            fdp.ConsumeIntegralInRange<size_t>(1U, 64U) * 4U;
        const auto           rawBody = fdp.ConsumeBytes<uint8_t>(bodySize);
        std::vector<uint8_t> body(bodySize, 0xAAU);
        if (!rawBody.empty())
        {
            std::memcpy(body.data(), rawBody.data(), rawBody.size());
        }

        input.assign(EMBR_BOOT_IMAGE_HEADER_SIZE, 0xFFU);
        oracleWriteU32(input.data(), EMBR_BOOT_IMAGE_MAGIC);
        oracleWriteU16(
            &input[EMBR_BOOT_IMAGE_OFF_HEADER_VERSION],
            EMBR_BOOT_IMAGE_HEADER_VERSION
        );
        oracleWriteU16(
            &input[EMBR_BOOT_IMAGE_OFF_HEADER_SIZE], EMBR_BOOT_IMAGE_HEADER_SIZE
        );
        oracleWriteU32(&input[EMBR_BOOT_IMAGE_OFF_BOARD_ID], 0x0F411E01U);
        oracleWriteU32(&input[EMBR_BOOT_IMAGE_OFF_LOAD_ADDRESS], 0x08010200U);
        oracleWriteU32(
            &input[EMBR_BOOT_IMAGE_OFF_BODY_SIZE],
            static_cast<uint32_t>(body.size())
        );
        oracleWriteU32(
            &input[EMBR_BOOT_IMAGE_OFF_BODY_CRC],
            oracleCrc32(body.data(), body.size())
        );
        std::array<uint8_t, 64U> fullHash{};
        crypto_sha512(fullHash.data(), body.data(), body.size());
        std::memcpy(
            &input[EMBR_BOOT_IMAGE_OFF_BODY_HASH], fullHash.data(), 32U
        );
        oracleWriteU32(&input[EMBR_BOOT_IMAGE_OFF_VERSION], 0x01020003U);
        oracleWriteU32(&input[EMBR_BOOT_IMAGE_OFF_SECURITY_COUNTER], 0U);
        oracleWriteU16(&input[EMBR_BOOT_IMAGE_OFF_MIN_PROTOCOL_MINOR], 0U);
        oracleWriteU16(&input[EMBR_BOOT_IMAGE_OFF_FLAGS], 0U);
        std::memset(&input[EMBR_BOOT_IMAGE_OFF_GIT_SHA], 0, 20U);

        const bool bSign = (mode == 2U) || fdp.ConsumeBool();
        oracleWriteU16(
            &input[EMBR_BOOT_IMAGE_OFF_SIGNATURE_SCHEME],
            bSign ? EMBR_BOOT_IMAGE_SIG_ED25519 : EMBR_BOOT_IMAGE_SIG_NONE
        );
        input[EMBR_BOOT_IMAGE_OFF_KEY_ID] = 0U;
        std::memset(&input[EMBR_BOOT_IMAGE_OFF_SIGNATURE], 0, 64U);
        if (bSign)
        {
            signingKeyA().sign(input.data());
            bExpectSignedByA = true;
        }
        embrBootImageHeaderSeal(input.data());
        input.insert(input.end(), body.begin(), body.end());

        // Mode 3 applies a fuzzed mutation and optionally re-seals the header CRC.
        if ((mode == 3U) && !input.empty())
        {
            const auto idx =
                fdp.ConsumeIntegralInRange<size_t>(0U, input.size() - 1U);
            input[idx] ^= fdp.ConsumeIntegralInRange<uint8_t>(1U, 0xFFU);
            if (fdp.ConsumeBool())
            {
                embrBootImageHeaderSeal(input.data());
            }
            bExpectSignedByA = false;
        }
    }

    const bool bWantOk = oracleCheckPackage(input);
    try
    {
        const Package pkg = Package::parse(input);
        if (!bWantOk)
        {
            std::abort();
        }
        if (pkg.bytes() != input)
        {
            std::abort();
        }
        if (pkg.isSignedBy(signingKeyB().publicKey) !=
            oracleEd25519Verify(input, signingKeyB().publicKey))
        {
            std::abort();
        }
        if (pkg.isSignedBy(signingKeyA().publicKey) !=
            oracleEd25519Verify(input, signingKeyA().publicKey))
        {
            std::abort();
        }
        if (bExpectSignedByA && !pkg.isSignedBy(signingKeyA().publicKey))
        {
            std::abort();
        }
        if (!pkg.isSigned() && (pkg.isSignedBy(signingKeyA().publicKey) ||
                                pkg.isSignedBy(signingKeyB().publicKey)))
        {
            std::abort();
        }
    }
    catch (const PackageError &)
    {
        if (bWantOk)
        {
            std::abort();
        }
    }
    catch (...)
    {
        std::abort();
    }

    return 0;
}
