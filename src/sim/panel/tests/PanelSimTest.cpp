/**
 * @file PanelSimTest.cpp
 * @brief Unit tests for embr::sim_panel: the frame protocol and parser, the
 *        bridge client, the USB host link and the fault-injecting transport.
 */

/* ==== Library Includes ==================================================== */
#include <embr/sim/panel/PanelProtocol.h>
#include <embr/sim/panel/RenodeBridgeClient.h>
#include <embr/sim/panel/UsbHostLink.h>
#include <embr/sim/test_support/TestSocket.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace
{

using namespace embr::sim;

/// The panel these tests use (a 320x240 ST7789).
constexpr uint16_t kLcdWidth  = 320U;
constexpr uint16_t kLcdHeight = 240U;
constexpr size_t   kFramePixelCount =
    static_cast<size_t>(kLcdWidth) * static_cast<size_t>(kLcdHeight);

/* ==== Internal Types ====================================================== */

using embr::test_support::TestSocket;

struct CapturedFrame
{
    FrameHeader header;
    uint16_t    firstPx;
    uint16_t    lastPx;
};

/* ==== Forward Declarations ================================================ */

std::vector<uint8_t> buildWireFrame(
    bool     bLedOn,
    uint8_t  backlightPct,
    uint16_t width,
    uint16_t height,
    uint16_t fillPixel
);
bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 3000);
void verifyCapturedFrames(
    const FrameStreamParser          &parser,
    const std::vector<CapturedFrame> &captured
);
void verifyLoopbackSnapshot(RenodeBridgeClient &client);

/* ==== Static Function Implementations ===================================== */

std::vector<uint8_t>
buildWireFrame
(
    bool     bLedOn,
    uint8_t  backlightPct,
    uint16_t width,
    uint16_t height,
    uint16_t fillPixel
)
{
    const size_t payloadBytes =
        static_cast<size_t>(width) * static_cast<size_t>(height) * 2U;
    std::vector<uint8_t> out(kFrameHeaderSize + payloadBytes, 0U);
    out[0] = static_cast<uint8_t>('V');
    out[1] = static_cast<uint8_t>('F');
    out[2] = bLedOn ? 1U : 0U;
    out[3] = backlightPct;
    out[4] = static_cast<uint8_t>(static_cast<unsigned int>(width) & 0xFFU);
    out[5] =
        static_cast<uint8_t>((static_cast<unsigned int>(width) >> 8U) & 0xFFU);
    out[6] = static_cast<uint8_t>(static_cast<unsigned int>(height) & 0xFFU);
    out[7] =
        static_cast<uint8_t>((static_cast<unsigned int>(height) >> 8U) & 0xFFU);

    const auto lo =
        static_cast<uint8_t>(static_cast<unsigned int>(fillPixel) & 0xFFU);
    const auto hi = static_cast<uint8_t>(
        (static_cast<unsigned int>(fillPixel) >> 8U) & 0xFFU
    );
    for (size_t i = kFrameHeaderSize; i + 1U < out.size(); i += 2U)
    {
        out[i]      = lo;
        out[i + 1U] = hi;
    }
    return out;
}

bool
waitUntil
(
    const std::function<bool()> &pred,
    int                          timeoutMs
)
{
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

void
verifyCapturedFrames
(
    const FrameStreamParser          &parser,
    const std::vector<CapturedFrame> &captured
)
{
    ASSERT_EQ(captured.size(), 2U);
    EXPECT_EQ(parser.framesDecoded(), 2U);
    EXPECT_GT(parser.resyncDrops(), 0U);

    EXPECT_TRUE(captured[0].header.bLedOn);
    EXPECT_EQ(captured[0].header.backlightPct, 80U);
    EXPECT_EQ(captured[0].firstPx, 0x1234U);
    EXPECT_EQ(captured[0].lastPx, 0x1234U);

    EXPECT_FALSE(captured[1].header.bLedOn);
    EXPECT_EQ(captured[1].header.backlightPct, 25U);
    EXPECT_EQ(captured[1].firstPx, 0xABCDU);
    EXPECT_EQ(captured[1].lastPx, 0xABCDU);
}

void
verifyLoopbackSnapshot
(
    RenodeBridgeClient &client
)
{
    PanelSnapshot snap;
    EXPECT_TRUE(client.consumeFrame(snap));
    EXPECT_TRUE(snap.bConnected);
    EXPECT_TRUE(snap.bLedOn);
    EXPECT_EQ(snap.backlightPct, 65U);
    EXPECT_EQ(snap.frameCount, 1U);
    ASSERT_EQ(snap.framebuffer.size(), kFramePixelCount);
    EXPECT_EQ(snap.framebuffer.front(), 0x5A5AU);
    EXPECT_EQ(snap.framebuffer.back(), 0x5A5AU);
    // Second consume without new frames returns false.
    EXPECT_FALSE(client.consumeFrame(snap));
}

} // namespace

/* ==== Tests =============================================================== */

TEST(
    PanelSimTest,
    CommandEncodingAndBacklightAlpha
)
{
    const auto encPos = encodeEncoderCmd(2U, 3);
    EXPECT_EQ(encPos, (std::array<uint8_t, 4>{'E', 2U, 3U, 0U}));

    const auto encNeg = encodeEncoderCmd(1U, -2);
    EXPECT_EQ(
        encNeg, (std::array<uint8_t, 4>{'E', 1U, static_cast<uint8_t>(-2), 0U})
    );

    const auto btnDown = encodeButtonCmd(1U, true);
    EXPECT_EQ(btnDown, (std::array<uint8_t, 4>{'B', 1U, 1U, 0U}));

    const auto btnUp = encodeButtonCmd(2U, false);
    EXPECT_EQ(btnUp, (std::array<uint8_t, 4>{'B', 2U, 0U, 0U}));

    EXPECT_EQ(backlightOverlayAlpha(100U), 0U);
    EXPECT_EQ(backlightOverlayAlpha(255U), 0U);
    EXPECT_EQ(backlightOverlayAlpha(0U), 255U);
    EXPECT_EQ(backlightOverlayAlpha(50U), 127U);
}

TEST(
    PanelSimTest,
    ParseFrameHeaderValidationAndClamping
)
{
    const uint8_t valid[8] = {
        'V',
        'F',
        1U,
        140U,
        static_cast<uint8_t>(kLcdWidth & 0xFFU),
        static_cast<uint8_t>(kLcdWidth >> 8U),
        static_cast<uint8_t>(kLcdHeight & 0xFFU),
        static_cast<uint8_t>(kLcdHeight >> 8U),
    };
    const auto hdr =
        parseFrameHeader(valid, sizeof(valid), kLcdWidth, kLcdHeight);
    ASSERT_TRUE(hdr.has_value());
    EXPECT_TRUE(hdr->bLedOn);
    EXPECT_EQ(hdr->backlightPct, 100U); // Clamped to [0..100]
    EXPECT_EQ(hdr->width, kLcdWidth);
    EXPECT_EQ(hdr->height, kLcdHeight);

    EXPECT_FALSE(
        parseFrameHeader(nullptr, 8U, kLcdWidth, kLcdHeight).has_value()
    );
    EXPECT_FALSE(
        parseFrameHeader(valid, 7U, kLcdWidth, kLcdHeight).has_value()
    );

    uint8_t badMagic[8];
    std::memcpy(badMagic, valid, sizeof(valid));
    badMagic[1] = 'X';
    EXPECT_FALSE(
        parseFrameHeader(badMagic, sizeof(badMagic), kLcdWidth, kLcdHeight)
            .has_value()
    );

    uint8_t badDims[8];
    std::memcpy(badDims, valid, sizeof(valid));
    badDims[4] = 0x00U;
    badDims[5] = 0x01U; // 256 != 320
    EXPECT_FALSE(
        parseFrameHeader(badDims, sizeof(badDims), kLcdWidth, kLcdHeight)
            .has_value()
    );
}

TEST(
    PanelSimTest,
    FrameStreamParserHandlesChunkingAndGarbageResync
)
{
    FrameStreamParser parser(kLcdWidth, kLcdHeight);

    // Prefix stream with garbage, a false 'V' byte, and an invalid-dimension
    // 'VF' header, followed by two back-to-back valid frames.
    std::vector<uint8_t> stream = {
        0x11U, 0x22U, 'V',   'X',   'V',   'V',   'F',
        0U,    50U,   0x01U, 0x00U, 0x01U, 0x00U,
    };
    const auto frame1 =
        buildWireFrame(true, 80U, kLcdWidth, kLcdHeight, 0x1234U);
    const auto frame2 =
        buildWireFrame(false, 25U, kLcdWidth, kLcdHeight, 0xABCDU);
    stream.insert(stream.end(), frame1.begin(), frame1.end());
    stream.insert(stream.end(), frame2.begin(), frame2.end());

    std::vector<CapturedFrame> captured;

    // Feed in odd 17-byte chunks across header/payload boundaries.
    for (size_t off = 0U; off < stream.size(); off += 17U)
    {
        const size_t chunkLen = std::min<size_t>(17U, stream.size() - off);
        (void)parser.feed(
            stream.data() + off, chunkLen,
            [&captured](const PanelFrame &f)
            {
                captured.push_back(
                    CapturedFrame{
                        .header  = f.header,
                        .firstPx = f.pixels.front(),
                        .lastPx  = f.pixels.back(),
                    }
                );
            }
        );
    }

    verifyCapturedFrames(parser, captured);
}

TEST(
    PanelSimTest,
    FrameStreamParserFollowsTheConfiguredPanelSize
)
{
    // A 480x320 panel: a parser built for it decodes the frame...
    const std::vector<uint8_t> wide =
        buildWireFrame(true, 70U, 480U, 320U, 0xBEEFU);
    FrameStreamParser wideParser(480U, 320U);
    EXPECT_EQ(wideParser.width(), 480U);
    EXPECT_EQ(wideParser.height(), 320U);

    std::vector<PanelFrame> frames;
    EXPECT_EQ(
        wideParser.feed(
            wide.data(), wide.size(),
            [&frames](const PanelFrame &f) { frames.push_back(f); }
        ),
        1U
    );
    ASSERT_EQ(frames.size(), 1U);
    EXPECT_EQ(frames[0].header.width, 480U);
    EXPECT_EQ(frames[0].header.height, 320U);
    ASSERT_EQ(frames[0].pixels.size(), 480U * 320U);
    EXPECT_EQ(frames[0].pixels.front(), 0xBEEFU);
    EXPECT_EQ(frames[0].pixels.back(), 0xBEEFU);

    // ...a parser for another size rejects it as a size mismatch...
    FrameStreamParser boardParser(kLcdWidth, kLcdHeight);
    EXPECT_EQ(boardParser.width(), kLcdWidth);
    EXPECT_EQ(boardParser.height(), kLcdHeight);
    EXPECT_EQ(boardParser.feed(wide.data(), wide.size(), nullptr), 0U);
    EXPECT_GT(boardParser.resyncDrops(), 0U);

    // ...and parseFrameHeader() checks against the size it is given.
    EXPECT_FALSE(
        parseFrameHeader(wide.data(), wide.size(), kLcdWidth, kLcdHeight)
            .has_value()
    );
    EXPECT_TRUE(
        parseFrameHeader(wide.data(), wide.size(), 480U, 320U).has_value()
    );
}

TEST(
    PanelSimTest,
    RenodeBridgeClientLoopbackRoundTrip
)
{
    // Bind an ephemeral loopback TCP server mimicking EmbrPanelBridge.cs.
    uint16_t         port     = 0U;
    const TestSocket listener = TestSocket::listenLoopback(port);
    ASSERT_TRUE(listener.isValid());

    std::atomic<bool>          bServerOk{false};
    std::array<uint8_t, 4>     rxCmd1{};
    std::array<uint8_t, 4>     rxCmd2{};
    std::array<uint8_t, 4>     rxCmd3{};
    std::array<uint8_t, 4>     rxCmd4{};
    const std::vector<uint8_t> txFrame =
        buildWireFrame(true, 65U, kLcdWidth, kLcdHeight, 0x5A5AU);

    std::thread mockRenode(
        [&listener, &txFrame, &rxCmd1, &rxCmd2, &rxCmd3, &rxCmd4, &bServerOk]
        {
            const TestSocket peer = listener.accept();
            if (!peer.isValid())
            {
                return;
            }
            // Push one complete RGB565 frame in two splits to test streaming
            // over TCP.
            const size_t                   split = 4096U;
            const std::span<const uint8_t> frame(txFrame);
            const bool bOk1 = peer.sendAll(frame.first(split));
            const bool bOk2 = bOk1 && peer.sendAll(frame.subspan(split));
            const bool bOk3 = bOk2 && peer.recvExact(rxCmd1);
            const bool bOk4 = bOk3 && peer.recvExact(rxCmd2);
            const bool bOk5 = bOk4 && peer.recvExact(rxCmd3);
            const bool bOk6 = bOk5 && peer.recvExact(rxCmd4);
            bServerOk.store(bOk6);
        }
    );

    RenodeBridgeClient client("127.0.0.1", port, kLcdWidth, kLcdHeight);
    client.start();

    ASSERT_TRUE(waitUntil(
        [&client] { return client.isConnected() && client.frameCount() >= 1U; }
    ));

    const PanelSnapshot directSnap = client.snapshot();
    EXPECT_TRUE(directSnap.bConnected);
    EXPECT_GE(directSnap.frameCount, 1U);
    EXPECT_EQ(directSnap.backlightPct, 65U);

    verifyLoopbackSnapshot(client);

    EXPECT_TRUE(client.sendEncoder(2U, -3));
    EXPECT_TRUE(client.sendButton(1U, true));
    EXPECT_TRUE(
        client.sendCommand(PanelCommand{PanelCommand::Kind::Encoder, 1U, 1})
    );
    EXPECT_TRUE(
        client.sendCommand(PanelCommand{PanelCommand::Kind::Button, 2U, 0})
    );

    mockRenode.join();
    EXPECT_TRUE(bServerOk.load());
    EXPECT_EQ(
        rxCmd1, (std::array<uint8_t, 4>{'E', 2U, static_cast<uint8_t>(-3), 0U})
    );
    EXPECT_EQ(rxCmd2, (std::array<uint8_t, 4>{'B', 1U, 1U, 0U}));
    EXPECT_EQ(rxCmd3, (std::array<uint8_t, 4>{'E', 1U, 1U, 0U}));
    EXPECT_EQ(rxCmd4, (std::array<uint8_t, 4>{'B', 2U, 0U, 0U}));

    client.stop();
}

TEST(
    PanelSimTest,
    ParsesUsbHostStateLines
)
{
    UsbHostState st;
    ASSERT_TRUE(parseUsbHostState("configured=1 dtr=0 suspended=1", st));
    EXPECT_TRUE(st.bConfigured);
    EXPECT_FALSE(st.bDtr);
    EXPECT_TRUE(st.bSuspended);
    EXPECT_FALSE(st.bConnected); // Only the link itself sets this.

    // A missing or malformed flag leaves the state as it was.
    EXPECT_FALSE(parseUsbHostState("configured=0 dtr=1", st));
    EXPECT_FALSE(parseUsbHostState("configured=0 xdtr=1 suspended=0", st));
    EXPECT_FALSE(parseUsbHostState("configured=x dtr=1 suspended=0", st));
    EXPECT_TRUE(st.bConfigured);
}

TEST(
    PanelSimTest,
    UsbHostLinkSendsSleepAndWakeToTheCommandPort
)
{
    // Stand-in for EmbrUsbOtgFs.cs: answers every command line with the
    // state, and records the commands.
    uint16_t         port     = 0U;
    const TestSocket listener = TestSocket::listenLoopback(port);
    ASSERT_TRUE(listener.isValid());

    std::atomic<bool> bSawSuspend{false};
    std::atomic<bool> bSawResume{false};
    std::thread       mockHost(
        [&listener, &bSawSuspend, &bSawResume]
        {
            const TestSocket       peer    = listener.accept();
            bool                   bAsleep = false;
            std::string            line;
            std::array<uint8_t, 1> ch{};
            while (!bSawResume.load() && peer.recvExact(ch))
            {
                if (ch[0] != '\n')
                {
                    line.push_back(static_cast<char>(ch[0]));
                    continue;
                }
                if (line == "suspend")
                {
                    bAsleep = true;
                    bSawSuspend.store(true);
                }
                else if (line == "resume")
                {
                    bAsleep = false;
                    bSawResume.store(true);
                }
                line.clear();
                const std::string reply =
                    std::string("configured=1 dtr=1 suspended=") +
                    (bAsleep ? "1\n" : "0\n");
                const std::span<const uint8_t> bytes(
                    reinterpret_cast<const uint8_t *>(reply.data()),
                    reply.size()
                );
                if (!peer.sendAll(bytes))
                {
                    return;
                }
            }
        }
    );

    UsbHostLink link("127.0.0.1", port);
    link.start();
    ASSERT_TRUE(waitUntil([&link] { return link.state().bConnected; }));
    EXPECT_TRUE(link.state().bDtr);
    EXPECT_FALSE(link.state().bSuspended);

    link.requestSleep(true);
    ASSERT_TRUE(waitUntil([&link] { return link.state().bSuspended; }));
    EXPECT_TRUE(bSawSuspend.load());

    link.requestSleep(false);
    ASSERT_TRUE(waitUntil([&bSawResume] { return bSawResume.load(); }));

    mockHost.join();
    link.stop();
}

/* ==== Host Controls ======================================================= */

TEST(
    PanelSimTest,
    UsbHostLinkSendsQueuedCommandsInOrder
)
{
    uint16_t         port     = 0U;
    const TestSocket listener = TestSocket::listenLoopback(port);
    ASSERT_TRUE(listener.isValid());

    std::vector<std::string> seen;
    std::atomic<bool>        bDone{false};
    std::thread              mockHost(
        [&listener, &seen, &bDone]
        {
            const TestSocket       peer = listener.accept();
            std::string            line;
            std::array<uint8_t, 1> ch{};
            while (!bDone.load() && peer.recvExact(ch))
            {
                if (ch[0] != '\n')
                {
                    line.push_back(static_cast<char>(ch[0]));
                    continue;
                }
                if (line != "state")
                {
                    seen.push_back(line);
                    if (line == "powercycle")
                    {
                        bDone.store(true);
                    }
                }
                line.clear();
                const std::string reply = "configured=1 dtr=0 suspended=0\n";
                if (!peer.sendAll(
                        std::span<const uint8_t>(
                            reinterpret_cast<const uint8_t *>(reply.data()),
                            reply.size()
                        )
                    ))
                {
                    return;
                }
            }
        }
    );

    UsbHostLink link("127.0.0.1", port);
    link.request(UsbHostCommand::OpenPort);
    link.request(UsbHostCommand::Touch);
    link.request(UsbHostCommand::Reset);
    link.request(UsbHostCommand::PowerCycle);
    link.start();
    ASSERT_TRUE(waitUntil([&bDone] { return bDone.load(); }));
    mockHost.join();
    link.stop();
    EXPECT_EQ(
        seen, (std::vector<std::string>{"open", "touch", "reset", "powercycle"})
    );
}
