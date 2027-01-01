/**
 * @file AnswerTimesTest.cpp
 * @brief Unit tests for AnswerTimes.
 */

/* ==== Application Includes ================================================ */
#include "AnswerTimes.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_protocol.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace embr::boot::tool
{

namespace
{

class StubTransport : public ByteTransport
{
  public:
    void queueFrame(
        uint8_t                  type,
        uint8_t                  seq,
        std::span<const uint8_t> payload
    )
    {
        std::array<uint8_t, EMBR_BOOT_MAX_ENCODED_FRAME> encoded{};
        size_t                                           len = 0;
        ASSERT_TRUE(embrBootFrameEncode(
            type, seq, payload.data(), static_cast<uint16_t>(payload.size()),
            encoded.data(), encoded.size(), &len
        ));
        ASSERT_GT(len, 0U);
        rx.insert(
            rx.end(), encoded.begin(),
            encoded.begin() + static_cast<std::ptrdiff_t>(len)
        );
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        writes.emplace_back(data.begin(), data.end());
    }

    size_t read(
        std::span<uint8_t> buffer,
        std::chrono::milliseconds /*timeout*/
    ) override
    {
        if (rx.empty())
        {
            return 0;
        }
        const size_t limit = maxChunk > 0 ? maxChunk : buffer.size();
        const size_t n     = std::min({buffer.size(), rx.size(), limit});
        for (size_t i = 0; i < n; ++i)
        {
            buffer[i] = rx.front();
            rx.pop_front();
        }
        return n;
    }

    void sleep(
        std::chrono::milliseconds duration
    ) override
    {
        slept += duration;
    }

    size_t                            maxChunk = 0;
    std::deque<uint8_t>               rx;
    std::vector<std::vector<uint8_t>> writes;
    std::chrono::milliseconds         slept{0};
};

std::filesystem::path
uniqueTempPath
(
    const std::string &name
)
{
    const auto dir = std::filesystem::temp_directory_path() /
                     "embr_boot_tool_answer_times_test";
    std::filesystem::create_directories(dir);
    return dir / name;
}

std::string
slurp
(
    const std::filesystem::path &path
)
{
    const std::ifstream in(path);
    std::ostringstream  ss;
    ss << in.rdbuf();
    return ss.str();
}

TEST(
    AnswerTimes,
    RecordsLongestPerCommandAndAppends
)
{
    const auto path = uniqueTempPath("longest.txt");
    std::filesystem::remove(path);

    StubTransport             inner;
    std::chrono::microseconds now{1000};
    const auto                clock = [&]
    {
        return now;
    };
    const std::array<uint8_t, 1> okPayload{EMBR_BOOT_OK};
    const std::array<uint8_t, 1> dummyReq{0x01};
    std::array<uint8_t, 128>     buf{};

    {
        AnswerTimes times(inner, clock, path.string());

        // GET_INFO answer 1: 500 us.
        times.write(dummyReq);
        now += std::chrono::microseconds(500);
        inner.queueFrame(
            static_cast<uint8_t>(
                EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT
            ),
            1, okPayload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);

        // GET_INFO answer 2: shorter (200 us) -> longest stays 500 us.
        times.write(dummyReq);
        now += std::chrono::microseconds(200);
        inner.queueFrame(
            static_cast<uint8_t>(
                EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT
            ),
            2, okPayload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);

        // GET_INFO answer 3: longer (900 us) -> longest becomes 900 us.
        times.write(dummyReq);
        now += std::chrono::microseconds(900);
        inner.queueFrame(
            static_cast<uint8_t>(
                EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT
            ),
            3, okPayload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);

        // STATUS answer delivered 1 byte at a time: 350 us.
        inner.maxChunk = 1;
        times.write(dummyReq);
        now += std::chrono::microseconds(350);
        inner.queueFrame(
            static_cast<uint8_t>(EMBR_BOOT_CMD_STATUS | EMBR_BOOT_RESPONSE_BIT),
            4, okPayload
        );
        while (times.read(buf, std::chrono::milliseconds(10)) > 0U)
        {
        }

        // Empty read does not break state; sleep forwards to inner.
        EXPECT_EQ(times.read(buf, std::chrono::milliseconds(10)), 0U);
        times.sleep(std::chrono::milliseconds(42));
        EXPECT_EQ(inner.slept, std::chrono::milliseconds(42));
        EXPECT_EQ(inner.writes.size(), 4U);
    }

    const std::string firstPass = slurp(path);
    EXPECT_NE(
        firstPass.find("command=1 answers=3 longest_us=900\n"),
        std::string::npos
    );
    EXPECT_NE(
        firstPass.find("command=6 answers=1 longest_us=350\n"),
        std::string::npos
    );

    // Second instance appends to the same file.
    inner.maxChunk = 0;
    {
        AnswerTimes times(inner, clock, path.string());
        times.write(dummyReq);
        now += std::chrono::microseconds(120);
        inner.queueFrame(
            static_cast<uint8_t>(EMBR_BOOT_CMD_REBOOT | EMBR_BOOT_RESPONSE_BIT),
            5, okPayload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);
    }
    const std::string secondPass = slurp(path);
    EXPECT_NE(
        secondPass.find("command=1 answers=3 longest_us=900\n"),
        std::string::npos
    );
    EXPECT_NE(
        secondPass.find("command=8 answers=1 longest_us=120\n"),
        std::string::npos
    );

    std::filesystem::remove(path);
}

TEST(
    AnswerTimes,
    IgnoresNonResponseAndUnsolicitedFrames
)
{
    const auto path = uniqueTempPath("ignored.txt");
    std::filesystem::remove(path);

    StubTransport             inner;
    std::chrono::microseconds now{5000};
    const auto                clock = [&]
    {
        return now;
    };
    const std::array<uint8_t, 1> payload{EMBR_BOOT_OK};
    const std::array<uint8_t, 1> dummyReq{0x01};
    std::array<uint8_t, 128>     buf{};

    {
        AnswerTimes times(inner, clock, path.string());

        // Response arriving before any write() is ignored.
        inner.queueFrame(
            static_cast<uint8_t>(
                EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT
            ),
            1, payload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);

        // Request frame (no RESPONSE_BIT) after a write() is ignored and does
        // not consume m_sent.
        times.write(dummyReq);
        now += std::chrono::microseconds(100);
        inner.queueFrame(EMBR_BOOT_CMD_GET_INFO, 2, payload);
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);

        // The real response after that still measures from the write().
        now += std::chrono::microseconds(250);
        inner.queueFrame(
            static_cast<uint8_t>(
                EMBR_BOOT_CMD_GET_INFO | EMBR_BOOT_RESPONSE_BIT
            ),
            3, payload
        );
        EXPECT_GT(times.read(buf, std::chrono::milliseconds(10)), 0U);
    }

    EXPECT_EQ(slurp(path), "command=1 answers=1 longest_us=350\n");
    std::filesystem::remove(path);
}

} // namespace

} // namespace embr::boot::tool
