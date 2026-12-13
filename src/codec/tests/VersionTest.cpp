/**
 * @file VersionTest.cpp
 * @brief The generated version header matches the module's module.cmake.
 */

#include <embr/version/codec.h>

#include <gtest/gtest.h>

#include <string>

TEST(
    CodecVersion,
    HeaderMatchesManifest
)
{
    const std::string text = std::to_string(EMBR_CODEC_VERSION_MAJOR) + "." +
                             std::to_string(EMBR_CODEC_VERSION_MINOR) + "." +
                             std::to_string(EMBR_CODEC_VERSION_PATCH);
    EXPECT_EQ(text, EMBR_CODEC_VERSION_STRING);
}
