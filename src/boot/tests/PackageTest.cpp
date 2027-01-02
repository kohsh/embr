/**
 * @file PackageTest.cpp
 * @brief `Package` and `PackageBuilder`: which packages are refused and why,
 *        signatures, seeds and versions.
 */

/* ==== Application Includes ================================================ */
#include "sim/SimHelpers.h"

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace embr::boot::test;

namespace
{

constexpr uint32_t kVersion = 0x01020003;

/** @brief The reason @p bytes are refused for, or "" if they aren't. */
std::string
refusal
(
    std::span<const uint8_t> bytes
)
{
    try
    {
        (void)fu::Package::parse(bytes);
        return {};
    }
    catch (const fu::PackageError &e)
    {
        return e.what();
    }
}

/** @brief Changes a good package's header, and seals it again. */
std::vector<uint8_t>
withHeader
(
    const std::function<void(embrBootImageHeader_t &)> &change
)
{
    auto                  bytes = makePackage(AppKind::Good, kVersion).bytes();
    embrBootImageHeader_t header;
    embrBootImageHeaderDecode(bytes.data(), &header);
    change(header);
    embrBootImageHeaderEncode(&header, bytes.data());
    embrBootImageHeaderSeal(bytes.data());
    return bytes;
}

} // namespace

TEST(
    PackageTest,
    NamesTheFirstFailedCheck
)
{
    const auto good = makePackage(AppKind::Good, kVersion).bytes();
    ASSERT_EQ(refusal(good), "");

    EXPECT_EQ(refusal({}), "package shorter than its header");
    EXPECT_EQ(
        refusal(std::span(good).first(EMBR_BOOT_IMAGE_HEADER_SIZE - 1U)),
        "package shorter than its header"
    );
    EXPECT_EQ(
        refusal(std::span(good).first(EMBR_BOOT_IMAGE_HEADER_SIZE)),
        "body larger than the package"
    );
    auto bytes = good;
    bytes.resize(good.size() + 4U);
    EXPECT_EQ(refusal(bytes), "body size doesn't match the package size");

    bytes     = good;
    bytes[0] ^= 1U;
    EXPECT_EQ(refusal(bytes), "not a firmware package (bad magic)");
    bytes                                  = good;
    bytes[EMBR_BOOT_IMAGE_OFF_RESERVED_A] ^= 1U;
    EXPECT_EQ(refusal(bytes), "header CRC mismatch");
    bytes         = good;
    bytes.back() ^= 1U;
    EXPECT_EQ(refusal(bytes), "body CRC mismatch");

    using Header = embrBootImageHeader_t;
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { ++h.headerVersion; })),
        "unknown header version"
    );
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { ++h.headerSize; })),
        "unknown header size"
    );
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { h.bodySize = 0U; })), "empty body"
    );
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { h.bodySize -= 1U; })),
        "body size not a multiple of 4"
    );
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { h.signatureScheme = 9U; })),
        "unknown signature scheme"
    );
    EXPECT_EQ(
        refusal(withHeader([](Header &h) { h.bodyHash[0] ^= 1U; })),
        "body hash mismatch"
    );
}

TEST(
    PackageTest,
    LoadsAFileAndSaysWhichOneIsMissing
)
{
    const auto        package = makePackage(AppKind::Good, kVersion);
    const std::string path    = ::testing::TempDir() + "embr_package_test.embr";
    {
        const auto    bytes = package.bytes();
        std::ofstream out(path, std::ios::binary);
        out.write(
            reinterpret_cast<const char *>(bytes.data()),
            static_cast<std::streamsize>(bytes.size())
        );
    }
    EXPECT_EQ(fu::Package::load(path).bytes(), package.bytes());
    EXPECT_EQ(fu::Package::load(path).versionString(), "1.2.3");
    std::filesystem::remove(path);

    try
    {
        (void)fu::Package::load(path);
        FAIL() << "the file is gone";
    }
    catch (const fu::PackageError &e)
    {
        EXPECT_NE(std::string(e.what()).find(path), std::string::npos);
    }
}

TEST(
    PackageTest,
    ChecksTheSignatureAgainstAKey
)
{
    const auto isSigned = makePackage(AppKind::Good, kVersion);
    EXPECT_TRUE(isSigned.isSigned());
    EXPECT_TRUE(isSigned.isSignedBy(testKey().publicKey));
    EXPECT_FALSE(isSigned.isSignedBy(testKey(0x77).publicKey));

    const auto isUnsigned = makePackage(AppKind::Good, kVersion, std::nullopt);
    EXPECT_FALSE(isUnsigned.isSigned());
    EXPECT_FALSE(isUnsigned.isSignedBy(testKey().publicKey));
}

TEST(
    PackageBuilderTest,
    PadsTheBodyWithErasedFlash
)
{
    const std::vector<uint8_t> body = {1U, 2U, 3U, 4U, 5U};
    const auto package = fu::PackageBuilder::build(body, {}, std::nullopt);
    const std::vector<uint8_t> padded = {1U, 2U, 3U, 4U, 5U, 0xFF, 0xFF, 0xFF};
    EXPECT_TRUE(std::ranges::equal(package.body(), padded));
}

TEST(
    PackageBuilderTest,
    ReadsASeedInHex
)
{
    // RFC 8032, test 1.
    const auto key = fu::SigningKey::fromSeedHex(
        "9d61b19deffd5a60ba844af492ec2cc4"
        "4449C5697B326919703BAC031CAE7F60\n"
    );
    const fu::Package::PublicKey expected = {
        0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe,
        0xd3, 0xc9, 0x64, 0x07, 0x3a, 0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6,
        0x23, 0x25, 0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a,
    };
    EXPECT_EQ(key.publicKey, expected);

    for (const size_t digits : {0U, 63U, 65U})
    {
        EXPECT_THROW(
            (void)fu::SigningKey::fromSeedHex(std::string(digits, 'a')),
            std::invalid_argument
        ) << digits;
    }
}

TEST(
    PackageBuilderTest,
    ParsesOnlyPlainVersions
)
{
    using fu::PackageBuilder;
    EXPECT_EQ(PackageBuilder::parseVersion("1.2.3"), kVersion);
    EXPECT_EQ(PackageBuilder::parseVersion("255.255.65535"), 0xFFFFFFFFU);

    for (const char *pText : {
             "",
             "1",
             "1.2",
             "1.2.",
             "1..3",
             "1.2.3.4",
             "1.2.3 ",
             " 1.2.3",
             "1. 2.3",
             "+1.2.3",
             "1.2.+3",
             "-0.1.2",
             "256.0.0",
             "0.256.0",
             "0.0.65536",
             "99999999999999999999999.0.0",
         })
    {
        EXPECT_THROW(
            (void)PackageBuilder::parseVersion(pText), std::invalid_argument
        ) << pText;
    }
}
