/**
 * @file ReleaseCatalogTest.cpp
 * @brief Unit tests for `embr::boot::ReleaseCatalog` (release list parsing,
 *        GitHub Releases adapter, board filtering, version codes and
 *        `SHA256SUMS` verification).
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/ReleaseCatalog.h>

/* ==== Third-Party Includes ================================================ */
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace embr::boot
{

namespace
{

constexpr std::string_view kGitHubReleasesJson = R"json(
[
  {
    "id": 1001,
    "tag_name": "v0.6.0-rc1",
    "draft": false,
    "prerelease": true,
    "published_at": "2027-01-02T00:00:00Z",
    "body": "Pre-release notes with \"quotes\" and \u2014 dash",
    "author": {"login": "ci-bot", "id": 42},
    "assets": [
      {"name": "SHA256SUMS", "size": 128, "browser_download_url": "https://example.invalid/rc/SHA256SUMS"},
      {"name": "widget-firmware-0.6.0-board-a.embr", "size": 32768, "browser_download_url": "https://example.invalid/rc/fw.embr"}
    ]
  },
  {
    "tag_name": "v0.4.0",
    "draft": false,
    "prerelease": false,
    "published_at": "2026-12-12T00:00:00Z",
    "assets": [
      {"name": "SHA256SUMS", "browser_download_url": "https://example.invalid/040/SHA256SUMS"},
      {"name": "widget-firmware-0.4.0-board-a.hex", "browser_download_url": "https://example.invalid/040/fw.hex"}
    ]
  },
  {
    "tag_name": "v0.5.0",
    "draft": false,
    "prerelease": false,
    "published_at": "2027-01-01T00:00:00Z",
    "assets": [
      {"name": "SHA256SUMS", "browser_download_url": "https://example.invalid/050/SHA256SUMS"},
      {"name": "widget-firmware-0.5.0-board-a.embr", "browser_download_url": "https://example.invalid/050/a.embr"},
      {"name": "widget-firmware-0.5.0-board-b.embr", "browser_download_url": "https://example.invalid/050/b.embr"},
      {"name": "widget-firmware-0.5.0-board-a-full.hex", "browser_download_url": "https://example.invalid/050/full.hex"},
      {"name": "other-firmware-0.5.0-board-a.embr", "browser_download_url": "https://example.invalid/050/other.embr"}
    ]
  },
  {
    "tag_name": "v0.5.1",
    "draft": true,
    "prerelease": false,
    "published_at": null,
    "assets": [
      {"name": "SHA256SUMS", "browser_download_url": "https://example.invalid/051/SHA256SUMS"},
      {"name": "widget-firmware-0.5.1-board-a.embr", "browser_download_url": "https://example.invalid/051/fw.embr"}
    ]
  },
  {
    "tag_name": "v0.4.5",
    "draft": false,
    "prerelease": false,
    "published_at": "2026-12-20T00:00:00Z",
    "assets": [
      {"name": "widget-firmware-0.4.5-board-a.embr", "browser_download_url": "https://example.invalid/045/fw.embr"}
    ]
  },
  {
    "tag_name": "v0.7.0",
    "draft": false,
    "prerelease": false,
    "published_at": "2027-02-01T00:00:00Z",
    "assets": [
      {"name": "SHA256SUMS", "browser_download_url": "https://example.invalid/070/SHA256SUMS"},
      {"name": "widget-firmware-0.7.0-board-a.embr", "browser_download_url": "https://example.invalid/070/fw.embr"}
    ]
  }
]
)json";

constexpr std::string_view kGenericReleaseListJson = R"json(
[
  {
    "tag": "v0.5.0",
    "publishedAt": "2027-01-01T00:00:00Z",
    "assets": [
      {"name": "SHA256SUMS", "url": "https://example.invalid/050/SHA256SUMS"},
      {"name": "widget-firmware-0.5.0-board-a.embr", "url": "https://example.invalid/050/fw.embr"}
    ]
  },
  {
    "tag": "v0.6.0-draft",
    "draft": true,
    "publishedAt": null,
    "assets": [
      {"name": "SHA256SUMS", "url": "https://example.invalid/060/SHA256SUMS"},
      {"name": "widget-firmware-0.6.0-board-a.embr", "url": "https://example.invalid/060/fw.embr"}
    ]
  },
  {
    "tag": "v1.0.0",
    "assets": [
      {"name": "SHA256SUMS", "url": "https://example.invalid/100/SHA256SUMS"},
      {"name": "widget-firmware-1.0.0-board-a.embr", "url": "https://example.invalid/100/fw.embr"}
    ]
  }
]
)json";

std::vector<uint8_t>
bytesOf
(
    std::string_view text
)
{
    std::vector<uint8_t> out;
    out.reserve(text.size());
    for (const char ch : text)
    {
        out.push_back(static_cast<uint8_t>(ch));
    }
    return out;
}

TEST(
    ReleaseCatalogTest,
    RejectsInvalidProductPrefix
)
{
    EXPECT_THROW((void)ReleaseCatalog(""), ReleaseCatalogError);
    EXPECT_THROW((void)ReleaseCatalog("Widget"), ReleaseCatalogError);
    EXPECT_THROW((void)ReleaseCatalog("my_product"), ReleaseCatalogError);
    EXPECT_THROW((void)ReleaseCatalog("a/b"), ReleaseCatalogError);
    EXPECT_NO_THROW((void)ReleaseCatalog("widget-2"));
}

TEST(
    ReleaseCatalogTest,
    ParsesVersionCodesAndRejectsInvalid
)
{
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("0.0.0"), 0x00000000U);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1.2.3"), 0x01020003U);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("255.255.65535"), 0xFFFFFFFFU);

    EXPECT_EQ(ReleaseCatalog::parseVersionCode(""), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1.2"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1.2.3.4"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("256.0.0"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1.300.0"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("0.0.65536"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("-1.0.0"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1.a.0"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode("1..0"), std::nullopt);
    EXPECT_EQ(ReleaseCatalog::parseVersionCode(" 1.2.3"), std::nullopt);
}

TEST(
    ReleaseCatalogTest,
    ParsesGitHubReleasesNewestFirstAndFilters
)
{
    const ReleaseCatalog catalog("widget");
    const auto releases = catalog.parseGitHubReleases(kGitHubReleasesJson);

    // Excludes pre-release (0.6.0-rc1), draft (0.5.1), release without
    // SHA256SUMS (0.4.5), release with only .hex (0.4.0), and other products.
    ASSERT_EQ(releases.size(), 3U);

    EXPECT_EQ(releases[0].version, "0.7.0");
    EXPECT_EQ(releases[0].versionCode, 0x00070000U);
    EXPECT_EQ(releases[0].boardTag, "board-a");
    EXPECT_EQ(releases[0].tag, "v0.7.0");
    EXPECT_EQ(releases[0].assetName, "widget-firmware-0.7.0-board-a.embr");
    EXPECT_EQ(releases[0].assetUrl, "https://example.invalid/070/fw.embr");
    EXPECT_EQ(releases[0].sumsUrl, "https://example.invalid/070/SHA256SUMS");
    EXPECT_EQ(releases[0].publishedAt, "2027-02-01T00:00:00Z");

    // Ties preserve asset order within the release.
    EXPECT_EQ(releases[1].version, "0.5.0");
    EXPECT_EQ(releases[1].boardTag, "board-a");
    EXPECT_EQ(releases[2].version, "0.5.0");
    EXPECT_EQ(releases[2].boardTag, "board-b");
}

TEST(
    ReleaseCatalogTest,
    ParsesHostAgnosticReleaseListJson
)
{
    const ReleaseCatalog catalog("widget");
    const auto releases = catalog.parseReleaseList(kGenericReleaseListJson);

    ASSERT_EQ(releases.size(), 2U);
    EXPECT_EQ(releases[0].version, "1.0.0");
    EXPECT_EQ(releases[0].publishedAt, "");
    EXPECT_EQ(releases[1].version, "0.5.0");
    EXPECT_EQ(releases[1].publishedAt, "2027-01-01T00:00:00Z");
}

TEST(
    ReleaseCatalogTest,
    FiltersByBoardAndExcludedVersion
)
{
    const ReleaseCatalog catalog("widget");
    const auto releases = catalog.parseGitHubReleases(kGitHubReleasesJson);

    const auto forA = ReleaseCatalog::filterForBoard(releases, "board-a");
    ASSERT_EQ(forA.size(), 2U);
    EXPECT_EQ(forA[0].version, "0.7.0");
    EXPECT_EQ(forA[1].version, "0.5.0");

    const auto withoutBundled =
        ReleaseCatalog::filterForBoard(releases, "board-a", 0x00050000U);
    ASSERT_EQ(withoutBundled.size(), 1U);
    EXPECT_EQ(withoutBundled[0].version, "0.7.0");

    EXPECT_TRUE(ReleaseCatalog::filterForBoard(releases, "").empty());
    EXPECT_TRUE(
        ReleaseCatalog::filterForBoard(releases, "unknown-board").empty()
    );
}

TEST(
    ReleaseCatalogTest,
    ParsesSumsAndVerifiesDownloads
)
{
    // Known SHA-256 of ASCII "abc":
    // ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
    const std::string sums =
        "ab12  widget-firmware-0.5.0-board-a.elf\r\n"
        "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD "
        "*widget-firmware-0.5.0-board-a.embr\r\n"
        "not-a-valid-line\n"
        "deadbeef  widget-firmware-0.5.0-badhex.embr\n";

    EXPECT_EQ(
        ReleaseCatalog::checksumFor("widget-firmware-0.5.0-board-a.embr", sums),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    );
    EXPECT_EQ(ReleaseCatalog::checksumFor("missing.embr", sums), std::nullopt);

    const auto payload = bytesOf("abc");
    EXPECT_EQ(
        ReleaseCatalog::verifyDownload(
            "widget-firmware-0.5.0-board-a.embr", sums, payload
        ),
        ChecksumStatus::Valid
    );

    const auto tampered = bytesOf("abd");
    EXPECT_EQ(
        ReleaseCatalog::verifyDownload(
            "widget-firmware-0.5.0-board-a.embr", sums, tampered
        ),
        ChecksumStatus::Mismatch
    );

    EXPECT_EQ(
        ReleaseCatalog::verifyDownload("missing.embr", sums, payload),
        ChecksumStatus::NotListed
    );

    EXPECT_EQ(
        ReleaseCatalog::verifyDownload(
            "widget-firmware-0.5.0-badhex.embr", sums, payload
        ),
        ChecksumStatus::Mismatch
    );
}

TEST(
    ReleaseCatalogTest,
    HandlesJsonEscapesAndSurrogatePairs
)
{
    const std::string json =
        R"([{"tag": "v1.0.0-\u0041\uD83D\uDE00", "publishedAt": "2027\/01\/01",)"
        R"( "assets": [{"name": "SHA256SUMS", "url": "https:\/\/example.invalid\/s"},)"
        R"( {"name": "widget-firmware-1.0.0-board-a.embr", "url": "https:\/\/example.invalid\/f"}]}])";

    const ReleaseCatalog catalog("widget");
    const auto           releases = catalog.parseReleaseList(json);
    ASSERT_EQ(releases.size(), 1U);
    EXPECT_EQ(releases[0].tag, "v1.0.0-A\xF0\x9F\x98\x80");
    EXPECT_EQ(releases[0].publishedAt, "2027/01/01");
    EXPECT_EQ(releases[0].assetUrl, "https://example.invalid/f");
}

TEST(
    ReleaseCatalogTest,
    RejectsMalformedJsonAndWrongShapes
)
{
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson(""), ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson("{}"), ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson("[1]"), ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson(
            R"([{"tag": 123, "assets": []}])"
        ),
        ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson(R"([{"tag": "v1"}])"),
        ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseGitHubReleasesJson(
            R"([{"tag_name": "v1", "draft": "no", "prerelease": false, "assets": []}])"
        ),
        ReleaseCatalogError
    );
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson("[] trailing"),
        ReleaseCatalogError
    );
    // Exceeds maximum JSON nesting depth.
    std::string deep(100U, '[');
    deep.append(100U, ']');
    EXPECT_THROW(
        (void)ReleaseCatalog::parseReleaseListJson(deep), ReleaseCatalogError
    );
}

} // namespace

} // namespace embr::boot
