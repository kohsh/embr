/**
 * @file ReleaseCatalog.cpp
 * @ingroup embr_boot_update
 * @brief Firmware release discovery, board filtering and `SHA256SUMS` checks.
 */

/* ==== Application Includes ================================================ */
#include "JsonValue.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/ReleaseCatalog.h>
#include <embr/link/pairing/Hex.h>
#include <embr/link/pairing/Sha256.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace embr::boot
{

namespace
{

constexpr std::string_view kFirmwareInfix = "-firmware-";
constexpr std::string_view kPackageSuffix = ".embr";
constexpr std::string_view kSumsAssetName = "SHA256SUMS";

bool
isSlugChar
(
    char ch
)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-';
}

bool
isValidSlug
(
    std::string_view text
)
{
    if (text.empty())
    {
        return false;
    }
    return std::ranges::all_of(text, isSlugChar);
}

bool
parseDecimalPart
(
    std::string_view text,
    uint32_t         maxValue,
    uint32_t        &out
)
{
    if (text.empty())
    {
        return false;
    }
    for (const char ch : text)
    {
        if (ch < '0' || ch > '9')
        {
            return false;
        }
    }
    uint32_t value = 0U;
    const auto [pEnd, ec] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || pEnd != text.data() + text.size() ||
        value > maxValue)
    {
        return false;
    }
    out = value;
    return true;
}

std::string
toLowerAscii
(
    std::string_view text
)
{
    std::string out;
    out.reserve(text.size());
    for (const char ch : text)
    {
        if (ch >= 'A' && ch <= 'Z')
        {
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        }
        else
        {
            out.push_back(ch);
        }
    }
    return out;
}

std::string
requireString
(
    const detail::JsonValue &object,
    std::string_view         field
)
{
    const auto *pValue = object.find(field);
    if (pValue == nullptr || !pValue->isString())
    {
        throw ReleaseCatalogError(
            "missing or non-string field '" + std::string(field) + "'"
        );
    }
    return pValue->asString();
}

bool
requireBool
(
    const detail::JsonValue &object,
    std::string_view         field
)
{
    const auto *pValue = object.find(field);
    if (pValue == nullptr || !pValue->isBool())
    {
        throw ReleaseCatalogError(
            "missing or non-boolean field '" + std::string(field) + "'"
        );
    }
    return pValue->asBool();
}

bool
optionalBool
(
    const detail::JsonValue &object,
    std::string_view         field,
    bool                     bDefault
)
{
    const auto *pValue = object.find(field);
    if (pValue == nullptr)
    {
        return bDefault;
    }
    if (!pValue->isBool())
    {
        throw ReleaseCatalogError(
            "non-boolean field '" + std::string(field) + "'"
        );
    }
    return pValue->asBool();
}

std::string
optionalNullableString
(
    const detail::JsonValue &object,
    std::string_view         field
)
{
    const auto *pValue = object.find(field);
    if (pValue == nullptr || pValue->isNull())
    {
        return {};
    }
    if (!pValue->isString())
    {
        throw ReleaseCatalogError(
            "non-string field '" + std::string(field) + "'"
        );
    }
    return pValue->asString();
}

std::vector<ReleaseAsset>
parseAssets
(
    const detail::JsonValue &object,
    std::string_view         urlField
)
{
    const auto *pAssets = object.find("assets");
    if (pAssets == nullptr || !pAssets->isArray())
    {
        throw ReleaseCatalogError("missing or non-array field 'assets'");
    }

    std::vector<ReleaseAsset> out;
    out.reserve(pAssets->asArray().size());
    for (const auto &asset : pAssets->asArray())
    {
        if (!asset.isObject())
        {
            throw ReleaseCatalogError("release asset entry must be an object");
        }
        out.push_back(
            ReleaseAsset{
                .name = requireString(asset, "name"),
                .url  = requireString(asset, urlField),
            }
        );
    }
    return out;
}

detail::JsonValue
parseJsonArray
(
    std::string_view json
)
{
    detail::JsonValue root;
    try
    {
        root = detail::JsonValue::parse(json);
    }
    catch (const detail::JsonParseError &err)
    {
        throw ReleaseCatalogError(err.what());
    }
    if (!root.isArray())
    {
        throw ReleaseCatalogError("release list root must be a JSON array");
    }
    return root;
}

struct ParsedAssetName
{
    std::string version;
    uint32_t    versionCode = 0U;
    std::string boardTag;
};

std::optional<ParsedAssetName>
matchPackageAsset
(
    std::string_view assetName,
    std::string_view prefix
)
{
    if (!assetName.starts_with(prefix) || !assetName.ends_with(kPackageSuffix))
    {
        return std::nullopt;
    }
    const size_t middleLen =
        assetName.size() - prefix.size() - kPackageSuffix.size();
    const std::string_view middle = assetName.substr(prefix.size(), middleLen);
    const size_t           dash   = middle.find('-');
    if (dash == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view versionText = middle.substr(0U, dash);
    const std::string_view boardTag    = middle.substr(dash + 1U);
    const auto             code = ReleaseCatalog::parseVersionCode(versionText);
    if (!code.has_value() || !isValidSlug(boardTag))
    {
        return std::nullopt;
    }
    return ParsedAssetName{
        .version     = std::string(versionText),
        .versionCode = *code,
        .boardTag    = std::string(boardTag),
    };
}

} // namespace

/* ==== Public Function Implementations ===================================== */

ReleaseCatalog::ReleaseCatalog
(
    std::string product
)
: m_product(std::move(product))
{
    if (!isValidSlug(m_product))
    {
        throw ReleaseCatalogError(
            "product prefix must be non-empty lowercase [a-z0-9-]"
        );
    }
}

std::vector<FirmwareRelease>
ReleaseCatalog::select
(
    std::span<const ReleaseEntry> entries
) const
{
    const std::string prefix = m_product + std::string(kFirmwareInfix);
    std::vector<FirmwareRelease> out;

    for (const auto &entry : entries)
    {
        if (entry.bDraft || entry.bPrerelease)
        {
            continue;
        }
        const auto sumsIt = std::ranges::find_if(
            entry.assets, [](const ReleaseAsset &asset)
            { return asset.name == kSumsAssetName && !asset.url.empty(); }
        );
        if (sumsIt == entry.assets.end())
        {
            continue;
        }

        for (const auto &asset : entry.assets)
        {
            if (asset.url.empty())
            {
                continue;
            }
            const auto parsed = matchPackageAsset(asset.name, prefix);
            if (!parsed.has_value())
            {
                continue;
            }
            out.push_back(
                FirmwareRelease{
                    .version     = parsed->version,
                    .versionCode = parsed->versionCode,
                    .boardTag    = parsed->boardTag,
                    .tag         = entry.tag,
                    .assetName   = asset.name,
                    .assetUrl    = asset.url,
                    .sumsUrl     = sumsIt->url,
                    .publishedAt = entry.publishedAt,
                }
            );
        }
    }

    std::ranges::stable_sort(
        out, [](const FirmwareRelease &lhs, const FirmwareRelease &rhs)
        { return lhs.versionCode > rhs.versionCode; }
    );
    return out;
}

std::vector<ReleaseEntry>
ReleaseCatalog::parseReleaseListJson
(
    std::string_view json
)
{
    const detail::JsonValue   root = parseJsonArray(json);
    std::vector<ReleaseEntry> out;
    out.reserve(root.asArray().size());

    for (const auto &item : root.asArray())
    {
        if (!item.isObject())
        {
            throw ReleaseCatalogError("release entry must be a JSON object");
        }
        out.push_back(
            ReleaseEntry{
                .tag         = requireString(item, "tag"),
                .bDraft      = optionalBool(item, "draft", false),
                .bPrerelease = optionalBool(item, "prerelease", false),
                .publishedAt = optionalNullableString(item, "publishedAt"),
                .assets      = parseAssets(item, "url"),
            }
        );
    }
    return out;
}

std::vector<ReleaseEntry>
ReleaseCatalog::parseGitHubReleasesJson
(
    std::string_view json
)
{
    const detail::JsonValue   root = parseJsonArray(json);
    std::vector<ReleaseEntry> out;
    out.reserve(root.asArray().size());

    for (const auto &item : root.asArray())
    {
        if (!item.isObject())
        {
            throw ReleaseCatalogError("GitHub release must be a JSON object");
        }
        out.push_back(
            ReleaseEntry{
                .tag         = requireString(item, "tag_name"),
                .bDraft      = requireBool(item, "draft"),
                .bPrerelease = requireBool(item, "prerelease"),
                .publishedAt = optionalNullableString(item, "published_at"),
                .assets      = parseAssets(item, "browser_download_url"),
            }
        );
    }
    return out;
}

std::vector<FirmwareRelease>
ReleaseCatalog::parseReleaseList
(
    std::string_view json
) const
{
    return select(parseReleaseListJson(json));
}

std::vector<FirmwareRelease>
ReleaseCatalog::parseGitHubReleases
(
    std::string_view json
) const
{
    return select(parseGitHubReleasesJson(json));
}

std::vector<FirmwareRelease>
ReleaseCatalog::filterForBoard
(
    std::span<const FirmwareRelease> releases,
    std::string_view                 boardTag,
    uint32_t                         excludeVersionCode
)
{
    if (boardTag.empty())
    {
        return {};
    }
    std::vector<FirmwareRelease> out;
    for (const auto &release : releases)
    {
        if (release.boardTag == boardTag &&
            (excludeVersionCode == 0U ||
             release.versionCode != excludeVersionCode))
        {
            out.push_back(release);
        }
    }
    return out;
}

std::optional<uint32_t>
ReleaseCatalog::parseVersionCode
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
    if (dot2 == std::string_view::npos ||
        text.find('.', dot2 + 1U) != std::string_view::npos)
    {
        return std::nullopt;
    }

    uint32_t major = 0U;
    uint32_t minor = 0U;
    uint32_t patch = 0U;
    if (!parseDecimalPart(text.substr(0U, dot1), 0xFFU, major) ||
        !parseDecimalPart(
            text.substr(dot1 + 1U, dot2 - dot1 - 1U), 0xFFU, minor
        ) ||
        !parseDecimalPart(text.substr(dot2 + 1U), 0xFFFFU, patch))
    {
        return std::nullopt;
    }
    return (major << 24U) | (minor << 16U) | patch;
}

std::optional<std::string>
ReleaseCatalog::checksumFor
(
    std::string_view assetName,
    std::string_view sumsText
)
{
    size_t pos = 0U;
    while (pos < sumsText.size())
    {
        const size_t     end  = sumsText.find('\n', pos);
        std::string_view line = end == std::string_view::npos
                                    ? sumsText.substr(pos)
                                    : sumsText.substr(pos, end - pos);
        pos = end == std::string_view::npos ? sumsText.size() : end + 1U;

        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1U);
        }

        // Split on ASCII spaces/tabs into exactly two fields: <hex> <file>.
        std::string_view fields[3];
        size_t           count = 0U;
        size_t           idx   = 0U;
        while (idx < line.size() && count < 3U)
        {
            while (idx < line.size() && (line[idx] == ' ' || line[idx] == '\t'))
            {
                ++idx;
            }
            if (idx >= line.size())
            {
                break;
            }
            const size_t start = idx;
            while (idx < line.size() && line[idx] != ' ' && line[idx] != '\t')
            {
                ++idx;
            }
            fields[count++] = line.substr(start, idx - start);
        }

        if (count != 2U)
        {
            continue;
        }
        std::string_view file = fields[1];
        if (!file.empty() && file.front() == '*')
        {
            file.remove_prefix(1U);
        }
        if (file == assetName)
        {
            return toLowerAscii(fields[0]);
        }
    }
    return std::nullopt;
}

ChecksumStatus
ReleaseCatalog::verifyDownload
(
    std::string_view         assetName,
    std::string_view         sumsText,
    std::span<const uint8_t> payload
)
{
    const auto wantHex = checksumFor(assetName, sumsText);
    if (!wantHex.has_value())
    {
        return ChecksumStatus::NotListed;
    }
    embr::link::Sha256Digest wantDigest{};
    if (!embr::link::Hex::decode(*wantHex, wantDigest))
    {
        return ChecksumStatus::Mismatch;
    }
    const embr::link::Sha256Digest gotDigest =
        embr::link::Sha256::digest(payload);
    return embr::link::Sha256::equalConstantTime(gotDigest, wantDigest)
               ? ChecksumStatus::Valid
               : ChecksumStatus::Mismatch;
}

} // namespace embr::boot
