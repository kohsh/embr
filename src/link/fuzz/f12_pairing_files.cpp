/**
 * @file f12_pairing_files.cpp
 * @brief F-12 fuzzer: PairingStore file loading/saving, HostKey::loadOrCreate(),
 *        and Hex::decode().
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/Hex.h>
#include <embr/link/pairing/HostKey.h>
#include <embr/link/pairing/PairingStore.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using embr::link::Hex;
using embr::link::HostKey;
using embr::link::PairingStore;

constexpr std::string_view kPairingTag = "embr-fuzz-pairing";
constexpr std::string_view kKeyTag     = "embr-fuzz-key";

/** @brief A folder of this process's own: two may run at once. */
struct TempDirGuard
{
    std::filesystem::path dir;

    TempDirGuard()
    : dir(std::filesystem::temp_directory_path() /
          ("embr_fuzz_f12_" + std::to_string(std::random_device{}())))
    {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
    }

    ~TempDirGuard()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    TempDirGuard(const TempDirGuard &)            = delete;
    TempDirGuard &operator=(const TempDirGuard &) = delete;
};

bool
isHexDigit
(
    char c
)
{
    return ((c >= '0') && (c <= '9')) || ((c >= 'a') && (c <= 'f')) ||
           ((c >= 'A') && (c <= 'F'));
}

char
toLowerAscii
(
    char c
)
{
    return ((c >= 'A') && (c <= 'F')) ? static_cast<char>(c - 'A' + 'a') : c;
}

std::optional<int64_t>
parseStrictInt64
(
    const std::string &s
)
{
    try
    {
        const long long v = std::stoll(s);
        return static_cast<int64_t>(v);
    }
    catch (const std::exception &)
    {
        return std::nullopt;
    }
}

int64_t
maxClockSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::duration::max()
    )
        .count();
}

void
fuzzHex
(
    FuzzedDataProvider &fdp
)
{
    const auto           outLen = fdp.ConsumeIntegralInRange<size_t>(0U, 48U);
    const auto           text   = fdp.ConsumeRandomLengthString(120U);
    std::vector<uint8_t> out(outLen);
    const bool           bOk = Hex::decode(text, out);

    bool bExpected = (text.size() == (outLen * 2U));
    if (bExpected)
    {
        for (const char c : text)
        {
            if (!isHexDigit(c))
            {
                bExpected = false;
                break;
            }
        }
    }
    if (bOk != bExpected)
    {
        std::abort();
    }
    if (bOk)
    {
        std::string lower = text;
        for (char &c : lower)
        {
            c = toLowerAscii(c);
        }
        if (Hex::encode(out) != lower)
        {
            std::abort();
        }
    }
}

struct ExpectedLineDevice
{
    std::string id;
    int64_t     pairedAt = 0;
    int64_t     lastSeen = 0;
};

std::vector<ExpectedLineDevice>
oracleParsePairingFile
(
    const std::string &content
)
{
    std::vector<ExpectedLineDevice> expected;
    std::istringstream              in(content);
    std::string                     line;
    if (!std::getline(in, line) || (line != (std::string(kPairingTag) + " 1")))
    {
        return expected;
    }
    const int64_t kMaxSec = maxClockSeconds();
    while (std::getline(in, line))
    {
        std::vector<std::string> fields;
        std::stringstream        ss(line);
        std::string              field;
        while (std::getline(ss, field, '\t'))
        {
            fields.push_back(field);
        }
        if ((fields.size() != 5U) || fields[0].empty() ||
            (fields[1].size() != 64U))
        {
            continue;
        }
        bool bValidHex = true;
        for (const char c : fields[1])
        {
            if (!isHexDigit(c))
            {
                bValidHex = false;
                break;
            }
        }
        if (!bValidHex)
        {
            continue;
        }
        const auto t1 = parseStrictInt64(fields[2]);
        const auto t2 = parseStrictInt64(fields[3]);
        if (!t1 || !t2 || (*t1 < 0) || (*t1 > kMaxSec) || (*t2 < 0) ||
            (*t2 > kMaxSec))
        {
            continue;
        }
        expected.push_back({.id = fields[0], .pairedAt = *t1, .lastSeen = *t2});
    }
    return expected;
}

std::string
buildPairingFileContent
(
    FuzzedDataProvider &fdp
)
{
    if (fdp.ConsumeBool())
    {
        return fdp.ConsumeRandomLengthString(512U);
    }
    std::string out = std::string(kPairingTag) + " 1\n";
    const auto  n   = fdp.ConsumeIntegralInRange<size_t>(0U, 5U);
    for (size_t i = 0U; i < n; ++i)
    {
        const auto kind = fdp.ConsumeIntegralInRange<uint8_t>(0U, 4U);
        if (kind == 0U)
        {
            // Valid line.
            const std::array<uint8_t, 32U> hash{};
            out += "dev" + std::to_string(i) + "\t" + Hex::encode(hash) +
                   "\t1700000000\t1700000100\tDevice\n";
        }
        else if (kind == 1U)
        {
            // Overflowing timestamp line (caught by fromUnix bounds).
            const std::array<uint8_t, 32U> hash{};
            out += "ovf" + std::to_string(i) + "\t" + Hex::encode(hash) +
                   "\t9223372036854775807\t1\tOverflow\n";
        }
        else if (kind == 2U)
        {
            // Negative timestamp line.
            const std::array<uint8_t, 32U> hash{};
            out += "neg" + std::to_string(i) + "\t" + Hex::encode(hash) +
                   "\t-5\t10\tNeg\n";
        }
        else
        {
            out += fdp.ConsumeRandomLengthString(96U) + "\n";
        }
    }
    return out;
}

void
fuzzPairingFile
(
    FuzzedDataProvider          &fdp,
    const std::filesystem::path &pairingPath
)
{
    const std::string content = buildPairingFileContent(fdp);
    {
        std::ofstream out(pairingPath, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    const auto expected = oracleParsePairingFile(content);

    PairingStore store(kPairingTag);
    store.setFile(pairingPath);
    const auto    loaded  = store.devices();
    const int64_t kMaxSec = maxClockSeconds();

    if (loaded.size() != expected.size())
    {
        std::abort();
    }
    for (const auto &dev : loaded)
    {
        const int64_t p = std::chrono::duration_cast<std::chrono::seconds>(
                              dev.pairedAt.time_since_epoch()
        )
                              .count();
        const int64_t l = std::chrono::duration_cast<std::chrono::seconds>(
                              dev.lastSeen.time_since_epoch()
        )
                              .count();
        if ((p < 0) || (p > kMaxSec) || (l < 0) || (l > kMaxSec))
        {
            std::abort();
        }
    }

    // Round-trip save & reload check when approving a device.
    if (fdp.ConsumeBool())
    {
        const auto pairing = store.approve("SavedDevice");
        if (pairing.has_value())
        {
            PairingStore reloaded(kPairingTag, pairingPath);
            if (!reloaded.authenticate(pairing->token).has_value())
            {
                std::abort();
            }
        }
    }
}

void
fuzzHostKeyFile
(
    FuzzedDataProvider          &fdp,
    const std::filesystem::path &keyPath
)
{
    std::string content;
    if (fdp.ConsumeBool())
    {
        content = fdp.ConsumeRandomLengthString(256U);
    }
    else
    {
        std::array<uint8_t, 32U> secret{};
        const auto               bytes = fdp.ConsumeBytes<uint8_t>(32U);
        if (!bytes.empty())
        {
            std::memcpy(secret.data(), bytes.data(), bytes.size());
        }
        content = std::string(kKeyTag) + " 1 " + Hex::encode(secret) + "\n";
        if (fdp.ConsumeBool() && !content.empty())
        {
            const auto idx =
                fdp.ConsumeIntegralInRange<size_t>(0U, content.size() - 1U);
            content[idx] = fdp.ConsumeIntegral<char>();
        }
    }

    {
        std::ofstream out(keyPath, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
    }

    const std::string prefix = std::string(kKeyTag) + " 1 ";
    std::string       firstLine;
    {
        std::istringstream iss(content);
        std::getline(iss, firstLine);
    }
    bool           bExpectedOk = false;
    HostKey::Bytes expectedSecret{};
    if (firstLine.starts_with(prefix))
    {
        const std::string_view hexPart =
            std::string_view(firstLine).substr(prefix.size());
        bExpectedOk = Hex::decode(hexPart, expectedSecret);
    }

    std::string error;
    const auto  pKey = HostKey::loadOrCreate(keyPath, kKeyTag, error);
    if (bExpectedOk)
    {
        if (!pKey || (pKey->secret() != expectedSecret))
        {
            std::abort();
        }
    }
    else if (pKey != nullptr)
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
    static const TempDirGuard kDirGuard;
    FuzzedDataProvider        fdp(pData, size);

    fuzzHex(fdp);
    fuzzPairingFile(fdp, kDirGuard.dir / "pairing.txt");
    fuzzHostKeyFile(fdp, kDirGuard.dir / "hostkey.txt");
    return 0;
}
