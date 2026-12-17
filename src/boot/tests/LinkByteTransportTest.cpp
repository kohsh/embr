/**
 * @file LinkByteTransportTest.cpp
 * @brief H-20: LinkByteTransport's blocking reads and writes over an
 *        in-memory link pair, and its errors when the link fails or drops.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/LinkByteTransport.h>
#include <embr/link/transport/InMemoryTransport.h>
#include <embr/link/transport/TcpClientTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace
{

using embr::boot::LinkByteTransport;
using embr::boot::TransportClosed;
using embr::link::InMemoryTransport;
using std::chrono::milliseconds;

} // namespace

TEST(
    LinkByteTransport,
    H20_ReadsAndWritesOverTheLink
)
{
    auto [pDevice, pHost] = InMemoryTransport::createPair();
    std::vector<uint8_t> atDevice;
    pDevice->setCallbacks(
        embr::link::TransportCallbacks{
            .onConnected     = {},
            .onDisconnected  = {},
            .onBytesReceived = [&atDevice](std::span<const uint8_t> data)
            { atDevice.insert(atDevice.end(), data.begin(), data.end()); },
        }
    );
    ASSERT_TRUE(pDevice->start());

    LinkByteTransport stream(pHost);

    const std::array<uint8_t, 3> request{0x01U, 0x02U, 0x03U};
    stream.write(request);
    EXPECT_EQ(atDevice, std::vector<uint8_t>(request.begin(), request.end()));

    std::array<uint8_t, 8> buffer{};
    EXPECT_EQ(stream.read(buffer, milliseconds(20)), 0U) << "nothing yet";

    const std::array<uint8_t, 5> reply{0xA0U, 0xA1U, 0xA2U, 0xA3U, 0xA4U};
    ASSERT_TRUE(pDevice->send(reply));
    std::array<uint8_t, 2> small{};
    ASSERT_EQ(stream.read(small, milliseconds(20)), 2U);
    EXPECT_EQ(small[0], 0xA0U);
    EXPECT_EQ(small[1], 0xA1U);
    ASSERT_EQ(stream.read(buffer, milliseconds(20)), 3U) << "the rest waits";
    EXPECT_EQ(buffer[0], 0xA2U);
    EXPECT_EQ(buffer[2], 0xA4U);

    pDevice->stop();
}

TEST(
    LinkByteTransport,
    H20_BufferedBytesComeBeforeTheDrop
)
{
    auto [pDevice, pHost] = InMemoryTransport::createPair();
    ASSERT_TRUE(pDevice->start());
    LinkByteTransport stream(pHost);

    const std::array<uint8_t, 2> last{0x55U, 0x66U};
    ASSERT_TRUE(pDevice->send(last));
    pDevice->disconnect("unplugged");

    std::array<uint8_t, 8> buffer{};
    EXPECT_EQ(stream.read(buffer, milliseconds(20)), 2U);
    EXPECT_THROW((void)stream.read(buffer, milliseconds(20)), TransportClosed);
    EXPECT_THROW(stream.write(last), TransportClosed);
    pDevice->stop();
}

TEST(
    LinkByteTransport,
    H20_ALinkThatNeverComesUpThrows
)
{
    auto [pDevice, pHost] = InMemoryTransport::createPair();
    // The other end never starts, so the link never connects.
    EXPECT_THROW(LinkByteTransport(pHost, milliseconds(50)), TransportClosed);
    (void)pDevice;
}

TEST(
    LinkByteTransport,
    H20_AFailedConnectThrowsAtOnce
)
{
    // Nothing listens on port 1: the connect fails and says so.
    const auto pClient = std::make_shared<embr::link::TcpClientTransport>(
        "127.0.0.1", uint16_t{1}, false
    );
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(
        LinkByteTransport(pClient, std::chrono::seconds(10)), TransportClosed
    );
    EXPECT_LT(
        std::chrono::steady_clock::now() - start, std::chrono::seconds(5)
    );
}
