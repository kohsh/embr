/**
 * @file f08_checksums.cpp
 * @brief F-08 fuzzer: `checksumFor()`, `verifyDownload()`, `parseVersionCode()`,
 *        `PackageBuilder::parseVersion()`, and independent SHA-256 verification.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/Package.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/boot/update/ReleaseCatalog.h>
#include <embr/link/pairing/Sha256.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using embr::boot::ChecksumStatus;
using embr::boot::Package;
using embr::boot::PackageBuilder;
using embr::boot::ReleaseCatalog;

uint32_t
rotr32
(
    uint32_t x,
    uint32_t n
)
{
    return (x >> n) | (x << (32U - n));
}

std::array<uint8_t, 32U>
oracleSha256
(
    std::span<const uint8_t> input
)
{
    static constexpr uint32_t kK[64] = {
        0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
        0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
        0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
        0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
        0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
        0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
        0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
        0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
        0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
        0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
        0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
        0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
        0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U,
    };
    uint32_t h[8] = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U,
    };

    std::vector<uint8_t> msg(input.begin(), input.end());
    const uint64_t       bits = static_cast<uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80U);
    while ((msg.size() % 64U) != 56U)
    {
        msg.push_back(0x00U);
    }
    for (int i = 7; i >= 0; --i)
    {
        msg.push_back(
            static_cast<uint8_t>(
                (bits >> (static_cast<unsigned>(i) * 8U)) & 0xFFU
            )
        );
    }

    for (size_t off = 0U; off < msg.size(); off += 64U)
    {
        uint32_t w[64]{};
        for (size_t i = 0U; i < 16U; ++i)
        {
            w[i] = (static_cast<uint32_t>(msg[off + (i * 4U)]) << 24U) |
                   (static_cast<uint32_t>(msg[off + (i * 4U) + 1U]) << 16U) |
                   (static_cast<uint32_t>(msg[off + (i * 4U) + 2U]) << 8U) |
                   static_cast<uint32_t>(msg[off + (i * 4U) + 3U]);
        }
        for (size_t i = 16U; i < 64U; ++i)
        {
            const uint32_t s0 = rotr32(w[i - 15U], 7U) ^
                                rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
            const uint32_t s1 = rotr32(w[i - 2U], 17U) ^
                                rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
            w[i]              = w[i - 16U] + s0 + w[i - 7U] + s1;
        }
        uint32_t a  = h[0];
        uint32_t b  = h[1];
        uint32_t c  = h[2];
        uint32_t d  = h[3];
        uint32_t e  = h[4];
        uint32_t f  = h[5];
        uint32_t g  = h[6];
        uint32_t hh = h[7];
        for (size_t i = 0U; i < 64U; ++i)
        {
            const uint32_t s1 = rotr32(e, 6U) ^ rotr32(e, 11U) ^ rotr32(e, 25U);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = hh + s1 + ch + kK[i] + w[i];
            const uint32_t s0 = rotr32(a, 2U) ^ rotr32(a, 13U) ^ rotr32(a, 22U);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2  = s0 + maj;
            hh                 = g;
            g                  = f;
            f                  = e;
            e                  = d + t1;
            d                  = c;
            c                  = b;
            b                  = a;
            a                  = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }

    std::array<uint8_t, 32U> out{};
    for (size_t i = 0U; i < 8U; ++i)
    {
        out[(i * 4U)]      = static_cast<uint8_t>(h[i] >> 24U);
        out[(i * 4U) + 1U] = static_cast<uint8_t>((h[i] >> 16U) & 0xFFU);
        out[(i * 4U) + 2U] = static_cast<uint8_t>((h[i] >> 8U) & 0xFFU);
        out[(i * 4U) + 3U] = static_cast<uint8_t>(h[i] & 0xFFU);
    }
    return out;
}

std::string
hexLower
(
    std::span<const uint8_t> bytes
)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string           out;
    out.reserve(bytes.size() * 2U);
    for (const uint8_t b : bytes)
    {
        out.push_back(kHex[b >> 4U]);
        out.push_back(kHex[b & 0x0FU]);
    }
    return out;
}

void
checkNistVectorsOnce()
{
    static const bool kChecked = []
    {
        // NIST FIPS 180-4 SHA-256("") and SHA-256("abc").
        const auto d0 = embr::link::Sha256::digest({});
        if (hexLower(d0) !=
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
        {
            std::abort();
        }
        const std::array<uint8_t, 3U> abc = {'a', 'b', 'c'};
        const auto                    d1  = embr::link::Sha256::digest(abc);
        if (hexLower(d1) !=
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
        {
            std::abort();
        }
        return true;
    }();
    (void)kChecked;
}

bool
parseChecksumLine
(
    std::string_view  line,
    std::string_view &digestOut,
    std::string_view &nameOut
)
{
    std::vector<std::string_view> toks;
    size_t                        i = 0U;
    while (i < line.size())
    {
        while ((i < line.size()) && ((line[i] == ' ') || (line[i] == '\t')))
        {
            ++i;
        }
        if (i >= line.size())
        {
            break;
        }
        const size_t start = i;
        while ((i < line.size()) && (line[i] != ' ') && (line[i] != '\t'))
        {
            ++i;
        }
        toks.push_back(line.substr(start, i - start));
    }
    if (toks.size() != 2U)
    {
        return false;
    }
    std::string_view name = toks[1];
    if (!name.empty() && (name.front() == '*'))
    {
        name.remove_prefix(1U);
    }
    digestOut = toks[0];
    nameOut   = name;
    return true;
}

std::optional<std::string>
oracleChecksumFor
(
    std::string_view assetName,
    std::string_view sumsText
)
{
    size_t pos = 0U;
    while (pos < sumsText.size())
    {
        const size_t     nl   = sumsText.find('\n', pos);
        std::string_view line = (nl == std::string_view::npos)
                                    ? sumsText.substr(pos)
                                    : sumsText.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? sumsText.size() : (nl + 1U);
        if (!line.empty() && (line.back() == '\r'))
        {
            line.remove_suffix(1U);
        }

        std::string_view digest;
        std::string_view name;
        if (parseChecksumLine(line, digest, name) && (name == assetName))
        {
            std::string lower;
            lower.reserve(digest.size());
            for (const char c : digest)
            {
                lower.push_back(
                    (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a')
                                           : c
                );
            }
            return lower;
        }
    }
    return std::nullopt;
}

bool
isValidHex64
(
    std::string_view s
)
{
    if (s.size() != 64U)
    {
        return false;
    }
    return std::ranges::all_of(
        s,
        [](char c)
        {
            return (
                (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                (c >= 'A' && c <= 'F')
            );
        }
    );
}

std::optional<uint32_t>
oracleParseVersionCode
(
    std::string_view s
)
{
    const size_t d1 = s.find('.');
    if (d1 == std::string_view::npos)
    {
        return std::nullopt;
    }
    const size_t d2 = s.find('.', d1 + 1U);
    if ((d2 == std::string_view::npos) ||
        (s.find('.', d2 + 1U) != std::string_view::npos))
    {
        return std::nullopt;
    }
    const auto parseNum =
        [](std::string_view part, uint32_t maxV, uint32_t &out)
    {
        if (part.empty())
        {
            return false;
        }
        uint64_t val = 0U;
        for (const char c : part)
        {
            if ((c < '0') || (c > '9'))
            {
                return false;
            }
            val = (val * 10U) + static_cast<uint64_t>(c - '0');
            if (val > maxV)
            {
                return false;
            }
        }
        out = static_cast<uint32_t>(val);
        return true;
    };
    uint32_t a = 0U;
    uint32_t b = 0U;
    uint32_t c = 0U;
    if (!parseNum(s.substr(0U, d1), 255U, a) ||
        !parseNum(s.substr(d1 + 1U, d2 - d1 - 1U), 255U, b) ||
        !parseNum(s.substr(d2 + 1U), 65535U, c))
    {
        return std::nullopt;
    }
    return (a << 24U) | (b << 16U) | c;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    checkNistVectorsOnce();
    FuzzedDataProvider fdp(pData, size);

    // 1. Checksums & SHA-256 verification.
    {
        const auto payloadLen = fdp.ConsumeIntegralInRange<size_t>(0U, 256U);
        const auto payload    = fdp.ConsumeBytes<uint8_t>(payloadLen);
        const auto digest     = oracleSha256(payload);
        if (embr::link::Sha256::digest(payload) != digest)
        {
            std::abort();
        }

        const std::string asset = fdp.ConsumeBool()
                                      ? "embr-firmware-1.0.0-bp.embr"
                                      : fdp.ConsumeRandomLengthString(48U);
        std::string       sumsText;
        if (fdp.ConsumeBool())
        {
            std::string listedHex = hexLower(digest);
            if (fdp.ConsumeBool())
            {
                // Uppercase hex check.
                for (char &c : listedHex)
                {
                    if (c >= 'a' && c <= 'f')
                    {
                        c = static_cast<char>(c - 'a' + 'A');
                    }
                }
            }
            if (fdp.ConsumeBool())
            {
                listedHex[0] = static_cast<char>(
                    static_cast<uint8_t>(listedHex[0]) ^ 0x01U
                );
            }
            sumsText =
                listedHex + (fdp.ConsumeBool() ? " *" : "  ") + asset + "\n";
        }
        else
        {
            sumsText = fdp.ConsumeRandomLengthString(256U);
        }

        const auto gotChecksum  = ReleaseCatalog::checksumFor(asset, sumsText);
        const auto wantChecksum = oracleChecksumFor(asset, sumsText);
        if (gotChecksum != wantChecksum)
        {
            std::abort();
        }

        const auto gotStatus =
            ReleaseCatalog::verifyDownload(asset, sumsText, payload);
        ChecksumStatus wantStatus = ChecksumStatus::NotListed;
        if (wantChecksum.has_value())
        {
            wantStatus = (isValidHex64(*wantChecksum) &&
                          (*wantChecksum == hexLower(digest)))
                             ? ChecksumStatus::Valid
                             : ChecksumStatus::Mismatch;
        }
        if (gotStatus != wantStatus)
        {
            std::abort();
        }
    }

    // 2. Version format -> parse round-trip.
    {
        const auto        ver = fdp.ConsumeIntegral<uint32_t>();
        const std::string txt = Package::formatVersion(ver);
        const auto        c1  = ReleaseCatalog::parseVersionCode(txt);
        const uint32_t    c2  = PackageBuilder::parseVersion(txt);
        if (!c1.has_value() || (*c1 != ver) || (c2 != ver))
        {
            std::abort();
        }

        const std::string fuzzedVer = fdp.ConsumeRandomLengthString(32U);
        if (ReleaseCatalog::parseVersionCode(fuzzedVer) !=
            oracleParseVersionCode(fuzzedVer))
        {
            std::abort();
        }
        try
        {
            const uint32_t parsed    = PackageBuilder::parseVersion(fuzzedVer);
            const auto     roundTrip = ReleaseCatalog::parseVersionCode(
                Package::formatVersion(parsed)
            );
            if (!roundTrip.has_value() || (*roundTrip != parsed))
            {
                std::abort();
            }
        }
        catch (const std::invalid_argument &e)
        {
            (void)e;
        }
        catch (const std::out_of_range &e)
        {
            (void)e;
        }
        catch (...)
        {
            std::abort();
        }
    }

    return 0;
}
