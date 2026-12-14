/**
 * @file FrameTest.cpp
 * @brief Unit tests for embr::codec's frame layer.
 */

/* ==== Library Includes ==================================================== */
#include <embr/codec/cobs.h>
#include <embr/codec/crc16.h>
#include <embr/codec/frame.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace
{

constexpr std::size_t kMaxPacket = 300U;
constexpr std::size_t kMaxFrame  = EMBR_FRAME_MAX_ENCODED_SIZE(kMaxPacket);

struct Received
{
    std::vector<std::vector<uint8_t>> packets;
};

void
onPacket
(
    const uint8_t *pPacket,
    std::size_t    packetLen,
    void          *pUserData
)
{
    static_cast<Received *>(pUserData)->packets.emplace_back(
        pPacket, pPacket + packetLen
    );
}

std::vector<uint8_t>
makePacket
(
    std::size_t len,
    uint8_t     seed
)
{
    std::vector<uint8_t> packet(len);
    for (std::size_t i = 0U; i < len; ++i)
    {
        // Zeros every fifth byte, so the COBS blocks vary in length.
        packet[i] = ((i % 5U) == 4U)
                        ? 0U
                        : static_cast<uint8_t>((seed + (i * 7U)) | 1U);
    }
    return packet;
}

std::vector<uint8_t>
encode
(
    const std::vector<uint8_t> &packet
)
{
    std::vector<uint8_t> frame(kMaxFrame);
    std::size_t          len = 0U;
    EXPECT_TRUE(embrFrameEncode(
        packet.data(), packet.size(), frame.data(), frame.size(), &len
    ));
    frame.resize(len);
    return frame;
}

class FrameTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        embrFrameDecoderInit(&m_decoder, m_buf.data(), m_buf.size(), 4U);
    }

    void feed(
        const std::vector<uint8_t> &bytes
    )
    {
        embrFrameDecoderFeed(
            &m_decoder, bytes.data(), bytes.size(), &onPacket, &m_received
        );
    }

    std::array<uint8_t, kMaxFrame> m_buf{};
    embrFrameDecoder_t             m_decoder{};
    Received                       m_received;
};

} // namespace

/* ==== Tests =============================================================== */

TEST(
    FrameEncode,
    MatchesCobsOfPacketAndCrc
)
{
    // Lengths around the 254-byte COBS block, with and without zeros.
    for (const std::size_t len : {1U, 4U, 252U, 253U, 254U, 255U, 300U})
    {
        for (const bool bZeros : {false, true})
        {
            std::vector<uint8_t> packet = makePacket(len, 3U);
            if (!bZeros)
            {
                for (uint8_t &byte : packet)
                {
                    byte |= 1U;
                }
            }
            std::vector<uint8_t> raw = packet;
            const uint16_t       crc = embrCrc16(packet.data(), packet.size());
            raw.push_back(static_cast<uint8_t>(crc & 0xFFU));
            raw.push_back(static_cast<uint8_t>(crc >> 8U));
            std::vector<uint8_t> expected(kMaxFrame);
            std::size_t          expectedLen = 0U;
            ASSERT_TRUE(embrCobsEncode(
                raw.data(), raw.size(), expected.data(), expected.size(),
                &expectedLen
            ));
            expected.resize(expectedLen);
            expected.push_back(EMBR_FRAME_DELIMITER);

            EXPECT_EQ(encode(packet), expected) << "len " << len;
        }
    }
}

TEST(
    FrameEncode,
    RefusesBadArgumentsAndSmallBuffers
)
{
    const std::vector<uint8_t> packet = makePacket(20U, 1U);
    std::array<uint8_t, 64U>   out{};
    std::size_t                len = 0U;
    EXPECT_FALSE(embrFrameEncode(nullptr, 1U, out.data(), out.size(), &len));
    EXPECT_FALSE(
        embrFrameEncode(packet.data(), 0U, out.data(), out.size(), &len)
    );
    EXPECT_FALSE(embrFrameEncode(packet.data(), 20U, nullptr, 0U, &len));
    EXPECT_FALSE(
        embrFrameEncode(packet.data(), 20U, out.data(), out.size(), nullptr)
    );
    const std::size_t need = encode(packet).size();
    EXPECT_FALSE(
        embrFrameEncode(packet.data(), 20U, out.data(), need - 1U, &len)
    );
    EXPECT_TRUE(embrFrameEncode(packet.data(), 20U, out.data(), need, &len));
    EXPECT_EQ(len, need);
}

TEST_F(
    FrameTest,
    RoundTripsByteByByte
)
{
    const std::vector<uint8_t> packet = makePacket(kMaxPacket, 9U);
    for (const uint8_t byte : encode(packet))
    {
        feed({byte});
    }
    ASSERT_EQ(m_received.packets.size(), 1U);
    EXPECT_EQ(m_received.packets[0], packet);
    EXPECT_EQ(m_decoder.framesOk, 1U);
}

TEST_F(
    FrameTest,
    DecodesBackToBackFrames
)
{
    const std::vector<uint8_t> a      = makePacket(6U, 1U);
    const std::vector<uint8_t> b      = makePacket(kMaxPacket, 2U);
    std::vector<uint8_t>       stream = encode(a);
    const std::vector<uint8_t> second = encode(b);
    stream.insert(stream.end(), second.begin(), second.end());
    feed(stream);
    ASSERT_EQ(m_received.packets.size(), 2U);
    EXPECT_EQ(m_received.packets[0], a);
    EXPECT_EQ(m_received.packets[1], b);
}

TEST_F(
    FrameTest,
    CorruptFrameIsDroppedAndTheNextOneDecodes
)
{
    const std::vector<uint8_t> packet  = makePacket(10U, 5U);
    std::vector<uint8_t>       bad     = encode(packet);
    bad[3]                            ^= 0x10U;
    feed(bad);
    feed(encode(packet));
    EXPECT_EQ(m_decoder.crcErrors + m_decoder.cobsErrors, 1U);
    ASSERT_EQ(m_received.packets.size(), 1U);
    EXPECT_EQ(m_received.packets[0], packet);
}

TEST_F(
    FrameTest,
    OversizeFrameIsDroppedUntilTheDelimiter
)
{
    std::vector<uint8_t> stream(kMaxFrame + 50U, 0x55U);
    stream.push_back(EMBR_FRAME_DELIMITER);
    const std::vector<uint8_t> packet = makePacket(8U, 4U);
    const std::vector<uint8_t> good   = encode(packet);
    stream.insert(stream.end(), good.begin(), good.end());
    feed(stream);
    EXPECT_EQ(m_decoder.overflowErrors, 1U);
    ASSERT_EQ(m_received.packets.size(), 1U);
    EXPECT_EQ(m_received.packets[0], packet);
}

TEST_F(
    FrameTest,
    ShortPacketCountsAsALengthError
)
{
    feed(encode(makePacket(3U, 6U)));
    EXPECT_EQ(m_decoder.lengthErrors, 1U);
    EXPECT_TRUE(m_received.packets.empty());
}

TEST_F(
    FrameTest,
    ResetDropsAPartialFrame
)
{
    const std::vector<uint8_t> packet = makePacket(12U, 7U);
    std::vector<uint8_t>       frame  = encode(packet);
    feed(std::vector<uint8_t>(frame.begin(), frame.begin() + 5));
    embrFrameDecoderReset(&m_decoder);
    feed(frame);
    ASSERT_EQ(m_received.packets.size(), 1U);
    EXPECT_EQ(m_received.packets[0], packet);
}
