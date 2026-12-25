/**
 * @file f07_release_json.cpp
 * @brief F-07 fuzzer: `ReleaseCatalog::parseReleaseListJson()`,
 *        `parseGitHubReleasesJson()`, `select()`, and deep-nesting safety.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/ReleaseCatalog.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using embr::boot::FirmwareRelease;
using embr::boot::ReleaseCatalog;
using embr::boot::ReleaseCatalogError;
using embr::boot::ReleaseEntry;

bool
isSlug
(
    std::string_view text
)
{
    if (text.empty())
    {
        return false;
    }
    return std::ranges::all_of(
        text,
        [](char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   (c == '-');
        }
    );
}

std::optional<uint32_t>
oracleParseVersion
(
    std::string_view text
)
{
    const size_t dot1 = text.find('.');
    if (dot1 == std::string_view::npos)
    {
        return std::nullopt;
    }
    const size_t dot2 = text.find('.', dot1 + 1U);
    if ((dot2 == std::string_view::npos) ||
        (text.find('.', dot2 + 1U) != std::string_view::npos))
    {
        return std::nullopt;
    }
    const auto parsePart = [](std::string_view s, uint32_t maxV, uint32_t &out)
    {
        if (s.empty())
        {
            return false;
        }
        uint64_t acc = 0U;
        for (const char c : s)
        {
            if ((c < '0') || (c > '9'))
            {
                return false;
            }
            acc = (acc * 10U) + static_cast<uint64_t>(c - '0');
            if (acc > maxV)
            {
                return false;
            }
        }
        out = static_cast<uint32_t>(acc);
        return true;
    };
    uint32_t maj = 0U;
    uint32_t min = 0U;
    uint32_t pat = 0U;
    if (!parsePart(text.substr(0U, dot1), 255U, maj) ||
        !parsePart(text.substr(dot1 + 1U, dot2 - dot1 - 1U), 255U, min) ||
        !parsePart(text.substr(dot2 + 1U), 65535U, pat))
    {
        return std::nullopt;
    }
    return (maj << 24U) | (min << 16U) | pat;
}

std::vector<FirmwareRelease>
oracleSelect
(
    std::string_view                 product,
    const std::vector<ReleaseEntry> &entries
)
{
    const std::string            prefix = std::string(product) + "-firmware-";
    const std::string            suffix = ".embr";
    std::vector<FirmwareRelease> out;

    for (const auto &entry : entries)
    {
        if (entry.bDraft || entry.bPrerelease)
        {
            continue;
        }
        std::string sumsUrl;
        for (const auto &a : entry.assets)
        {
            if ((a.name == "SHA256SUMS") && !a.url.empty())
            {
                sumsUrl = a.url;
                break;
            }
        }
        if (sumsUrl.empty())
        {
            continue;
        }
        for (const auto &a : entry.assets)
        {
            if (a.url.empty() || !a.name.starts_with(prefix) ||
                !a.name.ends_with(suffix))
            {
                continue;
            }
            const std::string_view mid = std::string_view(a.name).substr(
                prefix.size(), a.name.size() - prefix.size() - suffix.size()
            );
            const size_t dash = mid.find('-');
            if (dash == std::string_view::npos)
            {
                continue;
            }
            const auto verText  = mid.substr(0U, dash);
            const auto boardTag = mid.substr(dash + 1U);
            const auto code     = oracleParseVersion(verText);
            if (!code.has_value() || !isSlug(boardTag))
            {
                continue;
            }
            out.push_back(
                FirmwareRelease{
                    .version     = std::string(verText),
                    .versionCode = *code,
                    .boardTag    = std::string(boardTag),
                    .tag         = entry.tag,
                    .assetName   = a.name,
                    .assetUrl    = a.url,
                    .sumsUrl     = sumsUrl,
                    .publishedAt = entry.publishedAt,
                }
            );
        }
    }

    std::ranges::stable_sort(
        out, [](const FirmwareRelease &a, const FirmwareRelease &b)
        { return a.versionCode > b.versionCode; }
    );
    return out;
}

std::string
buildJsonFromDictionary
(
    FuzzedDataProvider &fdp,
    bool                bGitHub
)
{
    std::string json = "[";
    const auto  n    = fdp.ConsumeIntegralInRange<size_t>(0U, 4U);
    for (size_t i = 0U; i < n; ++i)
    {
        if (i > 0U)
        {
            json += ',';
        }
        const bool        bDraft   = fdp.ConsumeBool();
        const bool        bPre     = fdp.ConsumeBool();
        const bool        bHasSums = fdp.ConsumeBool();
        const auto        maj = fdp.ConsumeIntegralInRange<unsigned>(0U, 3U);
        const auto        min = fdp.ConsumeIntegralInRange<unsigned>(0U, 9U);
        const auto        pat = fdp.ConsumeIntegralInRange<unsigned>(0U, 20U);
        const std::string ver = std::to_string(maj) + "." +
                                std::to_string(min) + "." + std::to_string(pat);

        json += '{';
        json += bGitHub ? R"("tag_name":"v)" : R"("tag":"v)";
        json += ver;
        json += R"(",)";
        json += R"("draft":)";
        json += bDraft ? "true" : "false";
        json += ',';
        json += R"("prerelease":)";
        json += bPre ? "true" : "false";
        json += ',';
        json += bGitHub ? R"("published_at":"2026-01-01T00:00:00Z",)"
                        : R"("publishedAt":"2026-01-01T00:00:00Z",)";
        json += R"("assets":[)";
        bool bFirstAsset = true;
        if (bHasSums)
        {
            json        += R"({"name":"SHA256SUMS",")";
            json        += bGitHub ? "browser_download_url" : "url";
            json        += R"(":"https://example.invalid/SHA256SUMS"})";
            bFirstAsset  = false;
        }
        if (fdp.ConsumeBool())
        {
            if (!bFirstAsset)
            {
                json += ',';
            }
            const std::string board = fdp.ConsumeBool() ? "blackpill" : "pico2";
            json += R"({"name":"embr-firmware-)";
            json += ver;
            json += '-';
            json += board;
            json += R"(.embr",")";
            json += bGitHub ? "browser_download_url" : "url";
            json += R"(":"https://example.invalid/fw.embr"})";
        }
        json += "]}";
    }
    json += ']';

    if (fdp.ConsumeBool() && !json.empty())
    {
        const auto idx =
            fdp.ConsumeIntegralInRange<size_t>(0U, json.size() - 1U);
        json[idx] = fdp.ConsumeIntegral<char>();
    }
    return json;
}

void
checkSelectMatchesOracle
(
    const ReleaseCatalog            &catalog,
    const std::vector<ReleaseEntry> &entries
)
{
    const auto got  = catalog.select(entries);
    const auto want = oracleSelect(catalog.product(), entries);
    if (got != want)
    {
        std::abort();
    }
    for (size_t i = 0U; i < got.size(); ++i)
    {
        if ((i + 1U < got.size()) &&
            (got[i].versionCode < got[i + 1U].versionCode))
        {
            std::abort();
        }
        // Drafts and prereleases must never be offered.
        bool bFoundPublished = false;
        for (const auto &entry : entries)
        {
            if (!entry.bDraft && !entry.bPrerelease &&
                (entry.tag == got[i].tag))
            {
                bFoundPublished = true;
                break;
            }
        }
        if (!bFoundPublished)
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
    FuzzedDataProvider   fdp(pData, size);
    const ReleaseCatalog catalog("embr");

    // 1. Deep nesting check (no recursion / stack overflow).
    if (fdp.ConsumeBool())
    {
        const auto  depth = fdp.ConsumeIntegralInRange<size_t>(0U, 2000U);
        const bool  bObj  = fdp.ConsumeBool();
        std::string deep;
        if (bObj)
        {
            deep.reserve((depth * 6U) + 4U);
            for (size_t i = 0U; i < depth; ++i)
            {
                deep += R"({"a":)";
            }
            deep += '1';
            deep.append(depth, '}');
        }
        else
        {
            deep.append(depth, '[');
            deep += '1';
            deep.append(depth, ']');
        }
        try
        {
            (void)ReleaseCatalog::parseReleaseListJson(deep);
            if (depth >= 64U)
            {
                std::abort();
            }
        }
        catch (const ReleaseCatalogError &e)
        {
            (void)e;
        }
        catch (...)
        {
            std::abort();
        }
    }

    // 2. JSON parsing (both Embr and GitHub shapes, structured and raw).
    {
        const bool  bGitHub = fdp.ConsumeBool();
        std::string json;
        if (fdp.ConsumeBool())
        {
            json = buildJsonFromDictionary(fdp, bGitHub);
        }
        else
        {
            json = fdp.ConsumeRandomLengthString(512U);
        }

        try
        {
            const auto entries =
                bGitHub ? ReleaseCatalog::parseGitHubReleasesJson(json)
                        : ReleaseCatalog::parseReleaseListJson(json);
            checkSelectMatchesOracle(catalog, entries);
        }
        catch (const ReleaseCatalogError &e)
        {
            (void)e;
        }
        catch (...)
        {
            std::abort();
        }
    }

    // 3. Direct ReleaseEntry selection (guarantees drafts are never offered).
    {
        std::vector<ReleaseEntry> entries;
        const auto n = fdp.ConsumeIntegralInRange<size_t>(0U, 5U);
        for (size_t i = 0U; i < n; ++i)
        {
            ReleaseEntry entry;
            entry.tag         = "v" + std::to_string(i) + ".0.0";
            entry.bDraft      = fdp.ConsumeBool();
            entry.bPrerelease = fdp.ConsumeBool();
            entry.publishedAt = "2026-01-01T00:00:00Z";
            if (fdp.ConsumeBool())
            {
                entry.assets.push_back(
                    {.name = "SHA256SUMS", .url = "https://example.invalid/s"}
                );
            }
            if (fdp.ConsumeBool())
            {
                entry.assets.push_back(
                    {
                        .name = "embr-firmware-" + std::to_string(i) +
                                ".1.0-blackpill.embr",
                        .url  = "https://example.invalid/p",
                    }
                );
            }
            entries.push_back(std::move(entry));
        }
        checkSelectMatchesOracle(catalog, entries);
    }

    return 0;
}
