/**
 * @file ReleaseCatalog.h
 * @ingroup embr_boot_update
 * @brief Discovering firmware packages in a release list, picking the ones for
 *        a board, and checking downloads against `SHA256SUMS`.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace embr::boot
{

/**
 * @brief A release list could not be parsed or a catalog was configured with
 *        an invalid product prefix; the message says why.
 * @since boot_update 1.2.0
 */
class ReleaseCatalogError : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

/**
 * @brief One downloadable file attached to a release.
 * @since boot_update 1.2.0
 */
struct ReleaseAsset
{
    std::string
        name;        /**< File name (e.g. `SHA256SUMS` or a `.embr` package). */
    std::string url; /**< Download URL. */

    bool operator==(const ReleaseAsset &) const = default;
};

/**
 * @brief One host-agnostic release entry before catalog filtering.
 * @since boot_update 1.2.0
 */
struct ReleaseEntry
{
    std::string               tag; /**< Release tag (e.g. `v0.5.0`). */
    bool                      bDraft      = false; /**< Unpublished draft. */
    bool                      bPrerelease = false; /**< Pre-release. */
    std::string               publishedAt; /**< ISO-8601 timestamp, or empty. */
    std::vector<ReleaseAsset> assets;      /**< Attached files. */

    bool operator==(const ReleaseEntry &) const = default;
};

/**
 * @brief A published firmware package discovered in a release list.
 * @since boot_update 1.2.0
 */
struct FirmwareRelease
{
    std::string version; /**< `major.minor.patch` (e.g. `0.5.0`). */
    uint32_t    versionCode =
        0U; /**< Packed `(major << 24) | (minor << 16) | patch`. */
    std::string
        boardTag; /**< Board tag from the asset name (e.g. `blackpill-f411`). */
    std::string tag;       /**< Release tag (e.g. `v0.5.0`). */
    std::string assetName; /**< Package file name. */
    std::string assetUrl;  /**< Package download URL. */
    std::string sumsUrl; /**< `SHA256SUMS` download URL for the same release. */
    std::string publishedAt; /**< Release timestamp (ISO-8601), or empty. */

    bool operator==(const FirmwareRelease &) const = default;
};

/**
 * @brief Result of checking a downloaded package against `SHA256SUMS`.
 * @since boot_update 1.2.0
 */
enum class ChecksumStatus : uint8_t
{
    Valid,     /**< Download matches the SHA-256 listed for the asset. */
    NotListed, /**< The asset name was not found in `SHA256SUMS`. */
    Mismatch, /**< The asset was listed, but the downloaded bytes did not match. */
};

/**
 * @brief Discovers firmware packages in a release list, filters them for a
 *        board, and checks downloads against `SHA256SUMS`.
 *
 * Packages match `<product>-firmware-<major>.<minor>.<patch>-<board>.embr`
 * (lowercase ASCII letters, digits and hyphens in `<product>` and `<board>`),
 * in published (non-draft, non-prerelease) releases that also ship a
 * `SHA256SUMS` asset. Matches are ordered newest `versionCode` first.
 *
 * The catalog rules operate on host-agnostic `ReleaseEntry` records (or the
 * small Embr release list JSON shape via `parseReleaseListJson()`). For
 * projects hosted on GitHub, `parseGitHubReleasesJson()` and
 * `parseGitHubReleases()` adapt GitHub's "list releases" API response.
 *
 * @since boot_update 1.2.0
 */
class ReleaseCatalog
{
  public:
    /**
     * @brief Creates a catalog matching `<product>-firmware-<version>-<board>.embr`.
     * @param product Lowercase product prefix (`[a-z0-9-]+`).
     * @throws ReleaseCatalogError if @p product is empty or contains invalid characters.
     */
    explicit ReleaseCatalog(std::string product);

    /** @brief The product prefix this catalog matches. */
    [[nodiscard]] const std::string &product() const
    {
        return m_product;
    }

    /**
     * @brief Selects published firmware packages from @p entries: skips drafts,
     *        prereleases and releases without `SHA256SUMS`, keeps matching
     *        `.embr` packages, and orders them newest `versionCode` first.
     */
    [[nodiscard]] std::vector<FirmwareRelease>
    select(std::span<const ReleaseEntry> entries) const;

    /**
     * @brief Parses Embr's host-agnostic release list JSON array into
     *        `ReleaseEntry` records.
     *
     * Expected shape: an array of objects with string `tag`, optional boolean
     * `draft` and `prerelease` (default `false`), optional string or null
     * `publishedAt`, and array `assets` of objects with string `name` and
     * string `url`. Unknown fields are ignored.
     *
     * @throws ReleaseCatalogError on malformed JSON or wrong field types.
     */
    [[nodiscard]] static std::vector<ReleaseEntry>
    parseReleaseListJson(std::string_view json);

    /**
     * @brief Parses a GitHub "list releases" REST API JSON array into
     *        `ReleaseEntry` records (`tag_name`, `draft`, `prerelease`,
     *        `published_at`, `assets[{name, browser_download_url}]`).
     * @throws ReleaseCatalogError on malformed JSON or wrong field types.
     */
    [[nodiscard]] static std::vector<ReleaseEntry>
    parseGitHubReleasesJson(std::string_view json);

    /**
     * @brief Parses Embr's release list JSON and selects matching packages
     *        (`select(parseReleaseListJson(json))`).
     * @throws ReleaseCatalogError on malformed JSON or wrong field types.
     */
    [[nodiscard]] std::vector<FirmwareRelease>
    parseReleaseList(std::string_view json) const;

    /**
     * @brief Parses a GitHub "list releases" JSON array and selects matching
     *        packages (`select(parseGitHubReleasesJson(json))`).
     * @throws ReleaseCatalogError on malformed JSON or wrong field types.
     */
    [[nodiscard]] std::vector<FirmwareRelease>
    parseGitHubReleases(std::string_view json) const;

    /**
     * @brief Returns the releases in @p releases for @p boardTag, excluding
     *        @p excludeVersionCode when non-zero, preserving order. Returns
     *        empty if @p boardTag is empty.
     */
    [[nodiscard]] static std::vector<FirmwareRelease> filterForBoard(
        std::span<const FirmwareRelease> releases,
        std::string_view                 boardTag,
        uint32_t                         excludeVersionCode = 0U
    );

    /**
     * @brief Packs `"major.minor.patch"` as `(major << 24) | (minor << 16) | patch`.
     * @return `std::nullopt` if @p text is not three decimal numbers with
     *         `major <= 255`, `minor <= 255` and `patch <= 65535`.
     */
    [[nodiscard]] static std::optional<uint32_t>
    parseVersionCode(std::string_view text);

    /**
     * @brief Looks up the SHA-256 hex digest listed for @p assetName in a
     *        `SHA256SUMS` file (returned lowercase; strips a leading `*`
     *        binary marker from the filename).
     * @return `std::nullopt` if @p assetName is not listed.
     */
    [[nodiscard]] static std::optional<std::string>
    checksumFor(std::string_view assetName, std::string_view sumsText);

    /**
     * @brief Verifies @p payload against the SHA-256 listed for @p assetName
     *        in @p sumsText (`embr::link::Sha256`).
     */
    [[nodiscard]] static ChecksumStatus verifyDownload(
        std::string_view         assetName,
        std::string_view         sumsText,
        std::span<const uint8_t> payload
    );

  private:
    std::string m_product;
};

} // namespace embr::boot
