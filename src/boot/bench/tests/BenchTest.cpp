/**
 * @file BenchTest.cpp
 * @brief Unit tests for embr::boot_bench's fault-injecting transport.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/FaultyTransport.h>
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

using namespace embr::boot;

namespace
{

/** A transport that records writes and answers reads from a script. */
class RecordingTransport : public embr::boot::ByteTransport
{
  public:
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
        const size_t n = std::min(buffer.size(), toRead.size());
        std::copy_n(toRead.begin(), n, buffer.begin());
        toRead.erase(
            toRead.begin(), toRead.begin() + static_cast<std::ptrdiff_t>(n)
        );
        return n;
    }

    void sleep(
        std::chrono::milliseconds /*duration*/
    ) override
    {
    }

    std::vector<std::vector<uint8_t>> writes;
    std::vector<uint8_t>              toRead;
};

} // namespace

TEST(
    BenchTest,
    FaultyTransportCorruptsOneWriteThenDropsTheLink
)
{
    RecordingTransport           inner;
    FaultyTransport              faulty(inner);
    const std::array<uint8_t, 4> frame{1U, 2U, 3U, 4U};

    faulty.write(frame);
    faulty.corruptNextWrite();
    faulty.write(frame);
    faulty.write(frame);
    ASSERT_EQ(inner.writes.size(), 3U);
    EXPECT_EQ(
        inner.writes[0], std::vector<uint8_t>(frame.begin(), frame.end())
    );
    EXPECT_NE(inner.writes[1], inner.writes[0]); // one bit flipped
    EXPECT_EQ(inner.writes[1][2], frame[2] ^ 0x10U);
    EXPECT_EQ(inner.writes[2], inner.writes[0]); // only the one
    EXPECT_EQ(faulty.corruptedWrites(), 1);

    inner.toRead = {9U};
    std::array<uint8_t, 4> buf{};
    EXPECT_EQ(faulty.read(buf, std::chrono::milliseconds(1)), 1U);

    faulty.dropLink();
    EXPECT_THROW(faulty.write(frame), embr::boot::TransportClosed);
    EXPECT_THROW(
        (void)faulty.read(buf, std::chrono::milliseconds(1)),
        embr::boot::TransportClosed
    );
    EXPECT_EQ(inner.writes.size(), 3U);
}

TEST(
    BenchTest,
    FaultyTransportChangesOneWriteDataByteInAWellFormedFrame
)
{
    RecordingTransport inner;
    FaultyTransport    faulty(inner);
    const auto         frame = [](uint8_t type, std::vector<uint8_t> payload)
    {
        std::vector<uint8_t> out(EMBR_BOOT_MAX_ENCODED_FRAME);
        size_t               len = 0;
        EXPECT_TRUE(embrBootFrameEncode(
            type, 7, payload.data(), static_cast<uint16_t>(payload.size()),
            out.data(), out.size(), &len
        ));
        out.resize(len);
        return out;
    };
    const std::vector<uint8_t> status = frame(EMBR_BOOT_CMD_STATUS, {});
    const std::vector<uint8_t> write =
        frame(EMBR_BOOT_CMD_WRITE, {0, 0, 0, 0, 1, 2, 3, 4});

    faulty.corruptNextWriteData();
    faulty.write(status); // not a WRITE: left alone, still armed
    faulty.write(write);
    faulty.write(write); // only the one
    ASSERT_EQ(inner.writes.size(), 3U);
    EXPECT_EQ(inner.writes[0], status);
    EXPECT_EQ(inner.writes[2], write);
    EXPECT_EQ(faulty.corruptedWrites(), 1);

    // The changed frame still decodes: one data byte differs.
    struct Seen
    {
        int                  frames = 0;
        std::vector<uint8_t> payload;
    } seen;
    embrBootDecoder_t decoder;
    embrBootDecoderInit(&decoder);
    embrBootDecoderFeed(
        &decoder, inner.writes[1].data(), inner.writes[1].size(),
        [](const embrBootFrame_t *pFrame, void *pUser)
        {
            auto &s = *static_cast<Seen *>(pUser);
            ++s.frames;
            EXPECT_EQ(pFrame->type, EMBR_BOOT_CMD_WRITE);
            EXPECT_EQ(pFrame->seq, 7);
            s.payload.assign(
                pFrame->pPayload, pFrame->pPayload + pFrame->payloadLen
            );
        },
        &seen
    );
    EXPECT_EQ(seen.frames, 1);
    EXPECT_EQ(seen.payload, (std::vector<uint8_t>{0, 0, 0, 0, 1, 2, 2, 4}));
}
