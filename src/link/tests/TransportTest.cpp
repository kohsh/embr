/**
 * @file TransportTest.cpp
 * @brief Unit tests for `embr::link` implementations and serial
 *        auto-detection.
 */

/* ==== Application Includes ================================================ */
#include "EndpointRecorder.h"

/* ==== Library Includes ==================================================== */
#include <embr/link/serial/SerialDiscovery.h>
#include <embr/link/serial/SerialTouch.h>
#include <embr/link/serial/SerialTransport.h>
#include <embr/link/transport/InMemoryTransport.h>
#include <embr/link/transport/TcpClientTransport.h>
#include <embr/link/transport/TcpServerTransport.h>
#include <embr/sim/test_support/PseudoTerminal.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace
{

using namespace std::chrono_literals;
using embr::link::InMemoryTransport;
using embr::link::SerialConfig;
using embr::link::SerialTransport;
using embr::link::TcpClientTransport;
using embr::link::TcpServerTransport;
using embr::link::testing::EndpointRecorder;

} // namespace

/* ==== Tests =============================================================== */

TEST(
    TransportTest,
    InMemoryBidirectionalAndChunking
)
{
    EndpointRecorder serverRec;
    EndpointRecorder clientRec;

    auto [pServer, pClient] = InMemoryTransport::createPair();

    pServer->setCallbacks(serverRec.makeCallbacks());
    pClient->setCallbacks(clientRec.makeCallbacks());
    pServer->setMaxReceiveChunkSize(1U);

    EXPECT_FALSE(pServer->isConnected());
    EXPECT_TRUE(pServer->start());
    EXPECT_FALSE(pServer->isConnected());
    EXPECT_TRUE(pClient->start());

    EXPECT_TRUE(pServer->isConnected());
    EXPECT_TRUE(pClient->isConnected());
    EXPECT_EQ(serverRec.connectCount, 1);
    EXPECT_EQ(clientRec.connectCount, 1);

    const std::vector<uint8_t> c2s = {0x01U, 0x00U, 0x03U, 0xFEU, 0xFFU};
    const std::vector<uint8_t> s2c = {0xAAU, 0xBBU, 0xCCU};

    EXPECT_TRUE(pClient->send(c2s));
    EXPECT_TRUE(pServer->send(s2c));

    EXPECT_EQ(serverRec.copyReceived(), c2s);
    EXPECT_EQ(serverRec.receiveChunks, c2s.size());
    EXPECT_EQ(clientRec.copyReceived(), s2c);
    EXPECT_EQ(clientRec.receiveChunks, 1U);

    // Simulated disconnect & reconnect
    pServer->disconnect("cable pulled");
    EXPECT_FALSE(pServer->isConnected());
    EXPECT_FALSE(pClient->isConnected());
    EXPECT_FALSE(pClient->send(c2s));
    EXPECT_EQ(serverRec.disconnectCount, 1);
    EXPECT_EQ(clientRec.disconnectCount, 1);

    // Raw fault injection
    const std::vector<uint8_t> noise = {0xDEU, 0xADU};
    serverRec.clearReceived();
    pServer->injectIncomingBytes(noise);
    EXPECT_EQ(serverRec.copyReceived(), noise);

    pServer->connect();
    EXPECT_TRUE(pServer->isConnected());
    EXPECT_EQ(serverRec.connectCount, 2);

    pClient->stop();
    pServer->stop();
}

TEST(
    TransportTest,
    TcpClientComeAndGoLifecycle
)
{
    EndpointRecorder   serverRec;
    TcpServerTransport server("127.0.0.1", 0U);
    server.setCallbacks(serverRec.makeCallbacks());

    ASSERT_TRUE(server.start());
    const uint16_t port = server.boundPort();
    ASSERT_GT(port, 0U);

    const std::vector<uint8_t> binaryPayload = {
        0x00U, 0x01U, 0x02U, 0x03U, 0x0AU, 0x0DU, 0xFEU, 0xFFU, 0x00U,
    };

    // Session 1: first client connects, exchanges bytes, then terminates.
    {
        EndpointRecorder   client1Rec;
        TcpClientTransport client1("127.0.0.1", port, false);
        client1.setCallbacks(client1Rec.makeCallbacks());

        ASSERT_TRUE(client1.start());
        ASSERT_TRUE(serverRec.waitConnects(1));
        ASSERT_TRUE(client1Rec.waitConnects(1));
        EXPECT_TRUE(server.isConnected());
        EXPECT_TRUE(client1.isConnected());

        ASSERT_TRUE(client1.send(binaryPayload));
        ASSERT_TRUE(serverRec.waitBytes(binaryPayload.size()));
        EXPECT_EQ(serverRec.copyReceived(), binaryPayload);

        ASSERT_TRUE(server.send(binaryPayload));
        server.flush(50ms);
        ASSERT_TRUE(client1Rec.waitBytes(binaryPayload.size()));
        EXPECT_EQ(client1Rec.copyReceived(), binaryPayload);

        client1.stop();
    }

    // Server detects disconnect and stays alive listening for the next client.
    ASSERT_TRUE(serverRec.waitDisconnects(1));
    EXPECT_FALSE(server.isConnected());
    serverRec.clearReceived();

    // Session 2: a fresh client launches and connects to the same server.
    {
        EndpointRecorder   client2Rec;
        TcpClientTransport client2("127.0.0.1", port, false);
        client2.setCallbacks(client2Rec.makeCallbacks());

        ASSERT_TRUE(client2.start());
        ASSERT_TRUE(serverRec.waitConnects(2));
        ASSERT_TRUE(client2Rec.waitConnects(1));

        const std::vector<uint8_t> secondMsg = {0x42U, 0x00U, 0x99U};
        ASSERT_TRUE(client2.send(secondMsg));
        ASSERT_TRUE(serverRec.waitBytes(secondMsg.size()));
        EXPECT_EQ(serverRec.copyReceived(), secondMsg);

        client2.stop();
    }

    ASSERT_TRUE(serverRec.waitDisconnects(2));
    server.stop();
}

TEST(
    TransportTest,
    TcpClientAutoReconnectsWhenServerAppears
)
{
    // Pick an ephemeral port, stop server, start client with bAutoReconnect,
    // then restart server.
    uint16_t port = 0U;
    {
        TcpServerTransport probe("127.0.0.1", 0U);
        ASSERT_TRUE(probe.start());
        port = probe.boundPort();
        probe.stop();
    }
    ASSERT_GT(port, 0U);

    EndpointRecorder   clientRec;
    TcpClientTransport client("127.0.0.1", port, true, 50ms);
    client.setCallbacks(clientRec.makeCallbacks());
    client.disconnect(); // not running: it must not hold start() back
    ASSERT_TRUE(client.start());

    // Allow initial connect attempt to fail and schedule reconnect timer
    // before bringing server up.
    std::this_thread::sleep_for(80ms);

    // Start server shortly after client begins retrying.
    EndpointRecorder   serverRec;
    TcpServerTransport server("127.0.0.1", port);
    server.setCallbacks(serverRec.makeCallbacks());
    ASSERT_TRUE(server.start());

    ASSERT_TRUE(clientRec.waitConnects(1));
    ASSERT_TRUE(serverRec.waitConnects(1));

    // Manual disconnect and reconnect cycle
    client.disconnect();
    ASSERT_TRUE(clientRec.waitDisconnects(1));
    ASSERT_TRUE(serverRec.waitDisconnects(1));

    client.reconnect();
    ASSERT_TRUE(clientRec.waitConnects(2));
    ASSERT_TRUE(serverRec.waitConnects(2));

    client.stop();
    server.stop();
}

namespace
{

/** @brief Raw binary (NUL, ETX, CR, LF, XON/XOFF) passes untouched both ways. */
void
expectRawBytesBothWays
(
    const embr::test_support::PseudoTerminal &pty,
    SerialTransport                          &serial,
    EndpointRecorder                         &rec
)
{
    const std::vector<uint8_t> m2s = {
        0x00U, 0x03U, 0x0AU, 0x0DU, 0x11U, 0x13U, 0xFEU, 0xFFU, 0x00U,
    };
    ASSERT_TRUE(pty.writeMaster(m2s));
    ASSERT_TRUE(rec.waitBytes(m2s.size()));
    EXPECT_EQ(rec.copyReceived(), m2s);

    const std::vector<uint8_t> s2m = {0x5AU, 0x00U, 0xA5U, 0x03U, 0x00U};
    ASSERT_TRUE(serial.send(s2m));
    EXPECT_EQ(pty.readMaster(s2m.size(), 2s), s2m);
}

} // namespace

TEST(
    TransportTest,
    SerialTransportOverMacOSPty
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    // Close our extra slave fd after SerialTransport opens it.
    SerialConfig cfg;
    cfg.port              = pty.slavePath();
    cfg.baudRate          = 115200U;
    cfg.bAutoReconnect    = false;
    cfg.reconnectInterval = 50ms;

    EndpointRecorder rec;
    SerialTransport  serial(cfg);
    serial.setCallbacks(rec.makeCallbacks());

    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));
    pty.closeSlave();

    expectRawBytesBothWays(pty, serial, rec);

    // Closing master simulates cable unplug / peer termination.
    pty.closeMaster();

    ASSERT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(serial.isConnected());

    serial.stop();
}

namespace
{

/**
 * @brief Runs @p transport until its first connection, stops it in that
 *        callback, and checks that this thread can start it again.
 */
void
expectStartsAgainAfterAStopInItsCallback
(
    embr::link::ITransport &transport
)
{
    EndpointRecorder  rec;
    auto              callbacks = rec.makeCallbacks();
    std::atomic<bool> bStopNow{true};
    std::atomic<bool> bStartedInside{false};
    callbacks.onConnected = [&, onConnected = callbacks.onConnected]
    {
        if (bStopNow.exchange(false))
        {
            transport.stop();
            bStartedInside = transport.start();
        }
        onConnected();
    };
    transport.setCallbacks(callbacks);

    ASSERT_TRUE(transport.start());
    ASSERT_TRUE(rec.waitConnects(1));
    EXPECT_FALSE(bStartedInside) << "its own thread has to end first";
    EXPECT_FALSE(transport.isConnected());

    ASSERT_TRUE(transport.start());
    EXPECT_TRUE(rec.waitConnects(2));
    EXPECT_TRUE(transport.isConnected());
    transport.stop();
}

/**
 * @brief Sends to a peer that doesn't read, until @p transport refuses.
 * @return All that it accepted.
 */
std::vector<uint8_t>
sendUntilRefused
(
    embr::link::ITransport &transport,
    size_t                  chunkSize
)
{
    constexpr int        kMoreThanAnyQueue = 10000;
    std::vector<uint8_t> accepted;
    for (int i = 0; i < kMoreThanAnyQueue; ++i)
    {
        const std::vector<uint8_t> chunk(
            chunkSize, static_cast<uint8_t>(i % 251)
        );
        if (!transport.send(chunk))
        {
            return accepted;
        }
        accepted.insert(accepted.end(), chunk.begin(), chunk.end());
    }
    ADD_FAILURE() << "never said that its queue was full";
    return accepted;
}

/** @brief Waits for @p size bytes for as long as more keep coming, however
 *         slow the computer is. */
bool
waitWhileBytesCome
(
    EndpointRecorder &rec,
    size_t            size
)
{
    size_t before = 0U;
    while (!rec.waitBytes(size, 5s))
    {
        const size_t now = rec.copyReceived().size();
        if (now == before)
        {
            return false;
        }
        before = now;
    }
    return true;
}

/** @brief Whether @p client ends up connected and stays so, however many
 *         connections came and went before. */
bool
staysConnected
(
    EndpointRecorder   &rec,
    TcpClientTransport &client
)
{
    for (int gone = 0; rec.waitConnects(gone + 1); ++gone)
    {
        if (!rec.waitDisconnects(gone + 1, 50ms) && client.isConnected())
        {
            return true;
        }
        if (!rec.waitDisconnects(gone + 1))
        {
            return false;
        }
    }
    return false;
}

} // namespace

TEST(
    TransportTest,
    TcpClientStartsAgainAfterAStopInItsCallback
)
{
    TcpServerTransport server("127.0.0.1", 0U);
    ASSERT_TRUE(server.start());
    TcpClientTransport client("127.0.0.1", server.boundPort(), true, 50ms);
    expectStartsAgainAfterAStopInItsCallback(client);
}

TEST(
    TransportTest,
    TcpServerStartsAgainAfterAStopInItsCallback
)
{
    uint16_t port = 0U;
    {
        TcpServerTransport probe("127.0.0.1", 0U);
        ASSERT_TRUE(probe.start());
        port = probe.boundPort();
    }
    TcpServerTransport server("127.0.0.1", port);
    TcpClientTransport client("127.0.0.1", port, true, 50ms);
    ASSERT_TRUE(client.start());
    expectStartsAgainAfterAStopInItsCallback(server);
}

TEST(
    TransportTest,
    SerialTransportStartsAgainAfterAStopInItsCallback
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    SerialConfig cfg;
    cfg.port              = pty.slavePath();
    cfg.baudRate          = 115200U;
    cfg.reconnectInterval = 50ms;
    SerialTransport serial(cfg);
    expectStartsAgainAfterAStopInItsCallback(serial);
}

TEST(
    TransportTest,
    TcpSendRefusesWhatItsQueueCannotTake
)
{
    std::mutex       reading;
    EndpointRecorder serverRec;
    auto             callbacks = serverRec.makeCallbacks();
    callbacks.onBytesReceived =
        [&, onBytes = callbacks.onBytesReceived](std::span<const uint8_t> data)
    {
        const std::scoped_lock lock(reading);
        onBytes(data);
    };
    TcpServerTransport server("127.0.0.1", 0U);
    server.setCallbacks(callbacks);
    ASSERT_TRUE(server.start());

    EndpointRecorder   clientRec;
    TcpClientTransport client("127.0.0.1", server.boundPort(), false);
    client.setCallbacks(clientRec.makeCallbacks());
    ASSERT_TRUE(client.start());
    ASSERT_TRUE(clientRec.waitConnects(1));

    std::vector<uint8_t> accepted;
    {
        const std::scoped_lock lock(reading);
        accepted = sendUntilRefused(client, 4096U);
    }
    EXPECT_TRUE(waitWhileBytesCome(serverRec, accepted.size()));
    EXPECT_TRUE(serverRec.copyReceived() == accepted);
    EXPECT_TRUE(client.send(std::vector<uint8_t>{0x55U}));
    EXPECT_TRUE(serverRec.waitBytes(accepted.size() + 1U));
}

TEST(
    TransportTest,
    SerialSendRefusesWhatItsQueueCannotTake
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    SerialConfig cfg;
    cfg.port           = pty.slavePath();
    cfg.baudRate       = 115200U;
    cfg.bAutoReconnect = false;
    EndpointRecorder rec;
    SerialTransport  serial(cfg);
    serial.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));

    const auto accepted = sendUntilRefused(serial, 256U);
    EXPECT_TRUE(pty.readMaster(accepted.size(), 20s) == accepted);
}

TEST(
    TransportTest,
    TcpClientReportsAHostThatCannotBeFound
)
{
    // Longer than a host name can be, so that no name server is asked.
    EndpointRecorder   rec;
    TcpClientTransport client(std::string(300U, 'x'), 1U, false);
    client.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(client.start());
    EXPECT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(rec.lastDisconnectReason.empty());
}

TEST(
    TransportTest,
    TcpClientReportsARefusedConnection
)
{
    uint16_t port = 0U;
    {
        TcpServerTransport probe("127.0.0.1", 0U);
        ASSERT_TRUE(probe.start());
        port = probe.boundPort();
    }
    EndpointRecorder   rec;
    TcpClientTransport client("127.0.0.1", port, false);
    client.setCallbacks(rec.makeCallbacks());

    // Before start() there is nothing to drop, to try again or to send on.
    client.disconnect();
    client.reconnect();
    EXPECT_FALSE(client.send(std::vector<uint8_t>{1U}));

    ASSERT_TRUE(client.start());
    EXPECT_TRUE(client.start()) << "running already";
    EXPECT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(rec.lastDisconnectReason.empty());
    EXPECT_FALSE(client.isConnected());
    EXPECT_FALSE(client.send(std::vector<uint8_t>{1U}));

    // It can be told to try again.
    TcpServerTransport server("127.0.0.1", port);
    ASSERT_TRUE(server.start());
    client.reconnect();
    EXPECT_TRUE(rec.waitConnects(1));
}

TEST(
    TransportTest,
    TcpClientStaysAwayAfterDisconnect
)
{
    TcpServerTransport server("127.0.0.1", 0U);
    ASSERT_TRUE(server.start());
    EndpointRecorder   rec;
    TcpClientTransport client("127.0.0.1", server.boundPort(), true, 10ms);
    client.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(client.start());
    ASSERT_TRUE(rec.waitConnects(1));

    client.disconnect();
    ASSERT_TRUE(rec.waitDisconnects(1));
    EXPECT_FALSE(rec.waitConnects(2, 100ms)) << "only reconnect() ends it";
    client.reconnect();
    EXPECT_TRUE(rec.waitConnects(2));
}

TEST(
    TransportTest,
    FlushWaitsNoLongerThanItIsTold
)
{
    std::mutex         reading;
    EndpointRecorder   serverRec;
    TcpServerTransport server("127.0.0.1", 0U);
    auto               serverCallbacks = serverRec.makeCallbacks();
    serverCallbacks.onBytesReceived    = [&](std::span<const uint8_t>)
    {
        const std::scoped_lock lock(reading);
    };
    server.setCallbacks(serverCallbacks);
    ASSERT_TRUE(server.start());

    EndpointRecorder   rec;
    TcpClientTransport client("127.0.0.1", server.boundPort(), false);
    auto               callbacks = rec.makeCallbacks();
    callbacks.onConnected        = [&, onConnected = callbacks.onConnected]
    {
        // Here it would wait for itself, so it returns at once.
        EXPECT_TRUE(client.send(std::vector<uint8_t>{1U}));
        client.flush(1h);
        onConnected();
    };
    client.setCallbacks(callbacks);
    client.flush(1h); // nothing is connected
    ASSERT_TRUE(client.start());
    ASSERT_TRUE(rec.waitConnects(1));
    client.flush(1h); // all handed over soon

    const std::scoped_lock lock(reading);
    // A full queue can still empty into the system's buffers, which grow. They
    // have an end, so after some rounds there is something left to wait for.
    constexpr int kMoreThanAnyBuffer = 1000;
    bool          bWaited            = false;
    for (int i = 0; i < kMoreThanAnyBuffer && !bWaited; ++i)
    {
        (void)sendUntilRefused(client, 4096U);
        const auto before = std::chrono::steady_clock::now();
        client.flush(50ms);
        bWaited = std::chrono::steady_clock::now() - before >= 50ms;
    }
    EXPECT_TRUE(bWaited);
    EXPECT_TRUE(client.isConnected());
}

TEST(
    TransportTest,
    SerialTransportReportsAPortThatIsNotThere
)
{
    SerialConfig cfg;
    cfg.bAutoReconnect = false;
    EXPECT_FALSE(SerialTransport(cfg).start()) << "no port to open";

    const auto expectReported = [](const SerialConfig &config)
    {
        EndpointRecorder rec;
        SerialTransport  serial(config);
        serial.setCallbacks(rec.makeCallbacks());
        EXPECT_FALSE(serial.send(std::vector<uint8_t>{1U}));
        ASSERT_TRUE(serial.start());
        EXPECT_TRUE(serial.start()) << "running already";
        EXPECT_TRUE(rec.waitDisconnects(1));
        EXPECT_FALSE(rec.lastDisconnectReason.empty());
        EXPECT_FALSE(serial.isConnected());
        EXPECT_FALSE(serial.send(std::vector<uint8_t>{1U}));
        serial.flush(1h); // nothing to wait for
    };
    cfg.port = "embr-no-such-port";
    expectReported(cfg);

    cfg.port         = "auto";
    cfg.portResolver = []
    {
        return std::nullopt;
    };
    expectReported(cfg);
    cfg.portResolver = []
    {
        return std::string();
    };
    expectReported(cfg);
}

TEST(
    TransportTest,
    SerialFlushWaitsForTheBytesToGo
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());
    SerialConfig cfg;
    cfg.port           = pty.slavePath();
    cfg.bAutoReconnect = false;
    EndpointRecorder rec;
    SerialTransport  serial(cfg);
    auto             callbacks = rec.makeCallbacks();
    callbacks.onConnected      = [&, onConnected = callbacks.onConnected]
    {
        serial.flush(1h); // returns at once: it would wait for itself
        onConnected();
    };
    serial.setCallbacks(callbacks);
    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));

    const std::vector<uint8_t> bytes{1U, 2U, 3U};
    ASSERT_TRUE(serial.send(bytes));
    serial.flush(1h);
    EXPECT_EQ(pty.readMaster(bytes.size(), 2s), bytes);

    // Nobody reads, so these can't all go.
    (void)sendUntilRefused(serial, 256U);
    const auto before = std::chrono::steady_clock::now();
    serial.flush(50ms);
    EXPECT_GE(std::chrono::steady_clock::now() - before, 50ms);
}

TEST(
    TransportTest,
    TcpClientReconnectReplacesAnAttemptUnderWay
)
{
    for (const char *pHost : {"127.0.0.1", "localhost"})
    {
        TcpServerTransport server("127.0.0.1", 0U);
        ASSERT_TRUE(server.start());
        EndpointRecorder   rec;
        TcpClientTransport client(pHost, server.boundPort(), false);
        client.setCallbacks(rec.makeCallbacks());

        ASSERT_TRUE(client.start());
        client.reconnect(); // start() has only just begun to connect
        EXPECT_TRUE(staysConnected(rec, client)) << pHost;

        client.disconnect();
        EXPECT_TRUE(rec.waitDisconnects(1)) << pHost;
        client.reconnect();
        client.disconnect();
        client.reconnect();
        EXPECT_TRUE(staysConnected(rec, client)) << pHost;
        client.stop();
    }
}

TEST(
    TransportTest,
    SerialTransportKeepsItsPortToItself
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    SerialConfig cfg;
    cfg.port              = pty.slavePath();
    cfg.bAutoReconnect    = true;
    cfg.reconnectInterval = 50ms;

    EndpointRecorder firstRec;
    SerialTransport  first(cfg);
    first.setCallbacks(firstRec.makeCallbacks());
    ASSERT_TRUE(first.start());
    ASSERT_TRUE(firstRec.waitConnects(1));
    pty.closeSlave();

    // A second opener (another process, say) can't have it while it's held...
    EndpointRecorder secondRec;
    SerialTransport  second(cfg);
    second.setCallbacks(secondRec.makeCallbacks());
    ASSERT_TRUE(second.start());
    EXPECT_FALSE(secondRec.waitConnects(1, 300ms));

    // ...and gets it once it's let go.
    first.stop();
    EXPECT_TRUE(secondRec.waitConnects(1));
    second.stop();
}

TEST(
    TransportTest,
    SerialTouchLeavesAHeldPortAlone
)
{
    using embr::link::SerialTouchResult;
    using embr::link::touchSerialPort;
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    EXPECT_EQ(touchSerialPort(pty.slavePath()), SerialTouchResult::Touched);

    SerialConfig cfg;
    cfg.port           = pty.slavePath();
    cfg.bAutoReconnect = false;
    EndpointRecorder rec;
    SerialTransport  serial(cfg);
    serial.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1));
    EXPECT_EQ(touchSerialPort(pty.slavePath()), SerialTouchResult::Busy);
    EXPECT_EQ(touchSerialPort(pty.slavePath()), SerialTouchResult::Busy)
        << "being refused doesn't take the holder's claim away";
    serial.stop();
    EXPECT_EQ(touchSerialPort(pty.slavePath()), SerialTouchResult::Touched)
        << "free again, although the test still has it open";

    EXPECT_EQ(
        touchSerialPort(pty.slavePath() + "-missing"), SerialTouchResult::Failed
    );
}

TEST(
    TransportTest,
    SerialDiscoveryScoringAndSelection
)
{
    using namespace embr::link;

    const SerialMatchCriteria criteria{
        .manufacturer = "Acme Instruments",
        .product      = "Widget Controller",
        .serialPrefix = "ACM-",
    };

    SerialPortInfo bt{};
    bt.port    = "/dev/cu.Bluetooth-Incoming-Port";
    bt.product = "Bluetooth";
    EXPECT_EQ(scoreSerialPort(bt, criteria), 0);

    // Debugger UARTs never advertise the requested names, so they are never
    // auto-selected, whatever their VID/PID.
    SerialPortInfo stlink{};
    stlink.port    = "COM4";
    stlink.vid     = 0x0483U;
    stlink.pid     = 0x3752U;
    stlink.product = "STM32 STLink";
    EXPECT_EQ(scoreSerialPort(stlink, criteria), 0);

    SerialPortInfo cmsisDap{};
    cmsisDap.port    = "COM8";
    cmsisDap.vid     = 0x0D28U;
    cmsisDap.pid     = 0x0204U;
    cmsisDap.product = "CMSIS-DAP";
    EXPECT_EQ(scoreSerialPort(cmsisDap, criteria), 0);

    // VID/PID alone carry no weight.
    SerialPortInfo genericVcp{};
    genericVcp.port    = "COM6";
    genericVcp.vid     = 0x0483U;
    genericVcp.pid     = 0x5740U;
    genericVcp.product = "USB Serial Device";
    EXPECT_EQ(scoreSerialPort(genericVcp, criteria), 0);

    // Every combination of matching names ranks distinctly. Matching is
    // case-insensitive; product/manufacturer are substrings, serial a prefix.
    SerialPortInfo all{};
    all.port         = "COM5";
    all.manufacturer = "ACME INSTRUMENTS Ltd";
    all.product      = "acme widget controller";
    all.serialNumber = "acm-112233445566";
    EXPECT_EQ(scoreSerialPort(all, criteria), 100);

    SerialPortInfo serialProduct = all;
    serialProduct.manufacturer.clear();
    EXPECT_EQ(scoreSerialPort(serialProduct, criteria), 80);

    SerialPortInfo serialManufacturer = all;
    serialManufacturer.product.clear();
    EXPECT_EQ(scoreSerialPort(serialManufacturer, criteria), 65);

    SerialPortInfo productManufacturer = all;
    productManufacturer.serialNumber.clear();
    EXPECT_EQ(scoreSerialPort(productManufacturer, criteria), 55);

    SerialPortInfo serialOnly{};
    serialOnly.port         = "COM7";
    serialOnly.serialNumber = "ACM-AABBCCDDEEFF";
    EXPECT_EQ(scoreSerialPort(serialOnly, criteria), 45);

    SerialPortInfo productOnly{};
    productOnly.port    = "COM9";
    productOnly.product = "Widget Controller";
    EXPECT_EQ(scoreSerialPort(productOnly, criteria), 35);

    SerialPortInfo manufacturerOnly{};
    manufacturerOnly.port         = "COM10";
    manufacturerOnly.manufacturer = "Acme Instruments";
    EXPECT_EQ(scoreSerialPort(manufacturerOnly, criteria), 20);

    // The prefix must lead the serial number; elsewhere doesn't count.
    SerialPortInfo prefixInMiddle{};
    prefixInMiddle.port         = "COM11";
    prefixInMiddle.serialNumber = "XYZ-ACM-1234";
    EXPECT_EQ(scoreSerialPort(prefixInMiddle, criteria), 0);

    // Empty criteria fields never match, and an empty port is never scored.
    EXPECT_EQ(scoreSerialPort(all, SerialMatchCriteria{}), 0);
    SerialPortInfo noPort = all;
    noPort.port.clear();
    EXPECT_EQ(scoreSerialPort(noPort, criteria), 0);

    // The full match beats partial matches, debugger ports and unrelated
    // ports.
    const auto best1 = findBestSerialPort(
        {bt, stlink, cmsisDap, genericVcp, serialOnly, all}, criteria
    );
    ASSERT_TRUE(best1.has_value());
    EXPECT_EQ(best1->port, "COM5");

    // Ties resolve to the lexicographically smallest port.
    SerialPortInfo allTwin = all;
    allTwin.port           = "COM12";
    const auto best2       = findBestSerialPort({all, allTwin}, criteria);
    ASSERT_TRUE(best2.has_value());
    EXPECT_EQ(best2->port, "COM12");

    // Never falls back to a debugger UART or unrelated port.
    EXPECT_FALSE(
        findBestSerialPort({bt, stlink, cmsisDap, genericVcp}, criteria)
            .has_value()
    );
    EXPECT_FALSE(findBestSerialPort({bt}, criteria).has_value());

    // Human-readable formatting includes port, VID:PID (diagnostic only),
    // product, and serial.
    SerialPortInfo described = all;
    described.vid            = 0x1234U;
    described.pid            = 0xABCDU;
    const std::string desc   = formatSerialPortInfo(described);
    EXPECT_NE(desc.find("COM5"), std::string::npos);
    EXPECT_NE(desc.find("1234:ABCD"), std::string::npos);
    EXPECT_NE(desc.find("acme widget controller"), std::string::npos);
    EXPECT_NE(desc.find("acm-112233445566"), std::string::npos);
    SerialPortInfo plain{};
    plain.port = "COM1";
    EXPECT_EQ(formatSerialPortInfo(plain), "COM1 [non-USB]");

    EXPECT_STREQ(serialTouchResultName(SerialTouchResult::Touched), "touched");
    EXPECT_STREQ(serialTouchResultName(SerialTouchResult::Busy), "busy");
    EXPECT_STREQ(serialTouchResultName(SerialTouchResult::Failed), "failed");
}

TEST(
    TransportTest,
    SerialTransportDynamicPortResolverHotplug
)
{
    if (!embr::test_support::PseudoTerminal::isSupported())
    {
        GTEST_SKIP() << "No pseudo-terminal support on this platform";
    }
    embr::test_support::PseudoTerminal pty;
    ASSERT_TRUE(pty.open());

    // Simulate device absent on first 2 probes, then hot-plugged on probe 3.
    std::atomic<int> probes{0};
    SerialConfig     cfg;
    cfg.port              = "auto";
    cfg.baudRate          = 115200U;
    cfg.bAutoReconnect    = true;
    cfg.reconnectInterval = 30ms;
    cfg.portResolver = [&probes,
                        path = pty.slavePath()]() -> std::optional<std::string>
    {
        if (probes.fetch_add(1) < 2)
        {
            return std::nullopt;
        }
        return path;
    };

    EndpointRecorder rec;
    SerialTransport  serial(cfg);
    serial.setCallbacks(rec.makeCallbacks());

    ASSERT_TRUE(serial.start());
    ASSERT_TRUE(rec.waitConnects(1, 3s));
    EXPECT_GE(probes.load(), 3);
    EXPECT_NE(
        serial.endpointDescription().find(pty.slavePath()), std::string::npos
    );

    pty.closeSlave();
    pty.closeMaster();
    serial.stop();
}
