/**
 * @file BenchTest.cpp
 * @brief Unit tests for embr::boot_bench: FaultyTransport and FirmwareBench
 *        driven against embr::boot::sim::SimDevice over a local TCP adapter.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/bench/BenchHost.h>
#include <embr/boot/bench/FaultyTransport.h>
#include <embr/boot/bench/FirmwareBench.h>
#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/boot/sim/SimDevice.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/link/transport/TcpListener.h>
#include <embr/reference/blackpill/board.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace embr::boot;

namespace
{

constexpr size_t kUpdateBodySize = 16384U;
constexpr auto   kWaitTimeout    = std::chrono::seconds(20);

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

/** @brief Deterministic test Ed25519 key pair (mirrors SimHelpers.h). */
SigningKey
testKey
(
    uint8_t seedByte = 0x11U
)
{
    std::array<uint8_t, 32> seed{};
    for (size_t i = 0U; i < seed.size(); ++i)
    {
        seed[i] = static_cast<uint8_t>(seedByte + i);
    }
    return SigningKey::fromSeed(seed);
}

/** @brief Simulated board options with testKey() in slot 0. */
sim::SimDevice::Options
deviceOptions
(
    uint32_t seed = 1U
)
{
    sim::SimDevice::Options options;
    options.seed    = seed;
    options.pLayout = embrRefBlackPillBoardLayout();
    options.boardId = EMBR_REF_BOARD_ID;
    options.keys.emplace_back(0U, testKey().publicKey);
    return options;
}

/** @brief Builds a model-app package for the Black Pill reference layout. */
Package
makePackage
(
    sim::AppKind                     kind,
    uint32_t                         version,
    const std::optional<SigningKey> &key      = testKey(),
    size_t                           bodySize = kUpdateBodySize,
    uint8_t                          salt     = 0U,
    uint32_t                         boardId  = EMBR_REF_BOARD_ID
)
{
    const embrBootLayout_t *pLayout = embrRefBlackPillBoardLayout();
    PackageInfo             info;
    info.boardId     = boardId;
    info.loadAddress = pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
    info.version     = version;
    return PackageBuilder::build(
        sim::makeAppBody(
            bodySize, kind, salt, info.loadAddress, pLayout->ramStart
        ),
        info, key, 0U
    );
}

/** @brief RAII temporary directory cleaned up when the test ends. */
class TempDir
{
  public:
    explicit TempDir(
        std::string_view tag
    )
    {
        static std::atomic<uint64_t> counter{0U};
        const uint64_t               id = counter.fetch_add(1U);
        const auto                   stamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        m_path = std::filesystem::temp_directory_path() /
                 ("embr_bench_test_" + std::string(tag) + "_" +
                  std::to_string(stamp) + "_" + std::to_string(id));
        std::filesystem::create_directories(m_path);
    }

    ~TempDir()
    {
        try
        {
            std::error_code ec;
            std::filesystem::remove_all(m_path, ec);
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // Destructor must never propagate exceptions.
        }
    }

    TempDir(const TempDir &)            = delete;
    TempDir &operator=(const TempDir &) = delete;

    [[nodiscard]] const std::filesystem::path &path() const
    {
        return m_path;
    }

    [[nodiscard]] std::filesystem::path writePackage(
        std::string_view filename,
        const Package   &package
    ) const
    {
        const std::filesystem::path filePath = m_path / filename;
        const std::vector<uint8_t>  raw      = package.bytes();
        std::ofstream               out(filePath, std::ios::binary);
        out.write(
            reinterpret_cast<const char *>(raw.data()),
            static_cast<std::streamsize>(raw.size())
        );
        EXPECT_TRUE(out.good());
        return filePath;
    }

  private:
    std::filesystem::path m_path;
};

/** @brief Bounded predicate wait with no bare sleeps. */
bool
waitUntil
(
    const std::function<bool()> &pred,
    std::chrono::milliseconds    timeout = kWaitTimeout
)
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pred())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

/** @brief Waits until @p bench is idle and returns its final state. */
BenchState
waitForBenchIdle
(
    const FirmwareBench      &bench,
    std::chrono::milliseconds timeout = kWaitTimeout
)
{
    EXPECT_TRUE(waitUntil([&bench] { return !bench.state().bBusy; }, timeout));
    return bench.state();
}

/**
 * @brief Test-only adapter bridging an embr::boot::sim::SimDevice to the TCP
 *        data and USB-host command ports that FirmwareBench and UsbHostLink
 *        talk to (mirroring Renode's EmbrUsbHostServer.cs).
 */
class SimUsbHost
{
  public:
    explicit SimUsbHost(
        sim::SimDevice::Options options = deviceOptions()
    )
    : m_device(std::move(options)), m_dataListener(
                                        embr::link::TcpListenerConfig{
                                            .bindHost       = "127.0.0.1",
                                            .port           = 0U,
                                            .maxConnections = 16U,
                                        }
                                    ),
      m_cmdListener(
          embr::link::TcpListenerConfig{
              .bindHost       = "127.0.0.1",
              .port           = 0U,
              .maxConnections = 8U,
          }
      )
    {
    }

    ~SimUsbHost()
    {
        try
        {
            stop();
        }
        catch (...) // NOLINT(bugprone-empty-catch)
        {
            // Destructor must never propagate exceptions.
        }
    }

    SimUsbHost(const SimUsbHost &)            = delete;
    SimUsbHost &operator=(const SimUsbHost &) = delete;

    /** @brief Installs an image before start() (not thread-safe after start). */
    void install(
        const Package &package,
        bool           bConfirmed = true
    )
    {
        m_device.install(package.bytes(), bConfirmed);
    }

    /** @brief Powers on the board and starts both TCP servers and the ticker. */
    void start(
        bool bHoldButtonAtBoot = false
    )
    {
        m_device.powerOn();
        if (bHoldButtonAtBoot)
        {
            m_device.resetWithButton();
        }

        m_dataListener.setAcceptHandler(
            [this](const std::shared_ptr<embr::link::ITransport> &pConn)
            { attachDataConnection(pConn); }
        );
        m_cmdListener.setAcceptHandler(
            [this](const std::shared_ptr<embr::link::ITransport> &pConn)
            { attachCommandConnection(pConn); }
        );

        ASSERT_TRUE(m_dataListener.start());
        ASSERT_TRUE(m_cmdListener.start());
        m_tickThread = std::thread([this] { tickLoop(); });
    }

    void stop()
    {
        m_dataListener.stop();
        m_cmdListener.stop();

        std::vector<std::shared_ptr<embr::link::ITransport>> toStop;
        {
            const std::scoped_lock lock(m_mutex);
            m_bStop          = true;
            m_bPauseReleased = true;
            m_activeData.reset();
            toStop = std::move(m_connections);
            m_connections.clear();
        }
        m_cv.notify_all();

        for (const auto &pConn : toStop)
        {
            pConn->stop();
        }
        if (m_tickThread.joinable())
        {
            m_tickThread.join();
        }
    }

    [[nodiscard]] uint16_t dataPort() const
    {
        return m_dataListener.boundPort();
    }

    [[nodiscard]] uint16_t commandPort() const
    {
        return m_cmdListener.boundPort();
    }

    [[nodiscard]] std::string transportSpec() const
    {
        return "tcp:127.0.0.1:" + std::to_string(dataPort());
    }

    /** @brief Direct HostAction callback for FirmwareBench. */
    [[nodiscard]] FirmwareBench::HostAction hostAction()
    {
        return [this](embr::sim::UsbHostCommand cmd)
        {
            applyCommand(cmd);
        };
    }

    /** @brief Executes a USB host command synchronously under lock. */
    void applyCommand(
        embr::sim::UsbHostCommand cmd
    )
    {
        const std::scoped_lock lock(m_mutex);
        applyCommandLocked(cmd);
        m_cv.notify_all();
    }

    /** @brief Holds the button through a reset so the board enters update mode. */
    void resetWithButton()
    {
        const std::scoped_lock lock(m_mutex);
        m_rxBytes.clear();
        m_device.toHost().clear();
        m_bSuspended = false;
        m_device.resetWithButton();
        m_cv.notify_all();
    }

    /** @brief Sets the board's update/consent button state. */
    void setButton(
        bool bDown
    )
    {
        const std::scoped_lock lock(m_mutex);
        m_device.setButton(bDown);
        m_cv.notify_all();
    }

    /** @brief Advances simulated device time deterministically. */
    void advanceMs(
        uint32_t ms
    )
    {
        const std::scoped_lock lock(m_mutex);
        m_device.run(ms);
        m_cv.notify_all();
    }

    /**
     * @brief Pauses incoming writes once the session has written at least
     *        @p bytes, so a test can deterministically inspect WRITING state
     *        and overlapping-job rejection before calling releasePause().
     */
    void armPauseAtBytes(
        uint32_t bytes
    )
    {
        const std::scoped_lock lock(m_mutex);
        m_pauseAtBytes   = bytes;
        m_bPaused        = false;
        m_bPauseReleased = false;
    }

    [[nodiscard]] bool waitUntilPaused(
        std::chrono::milliseconds timeout = kWaitTimeout
    )
    {
        std::unique_lock lock(m_mutex);
        return m_cv.wait_for(
                   lock, timeout, [this] { return m_bPaused || m_bStop; }
               ) &&
               m_bPaused;
    }

    void releasePause()
    {
        const std::scoped_lock lock(m_mutex);
        m_bPauseReleased = true;
        m_bPaused        = false;
        m_pauseAtBytes   = 0U;
        m_cv.notify_all();
    }

    [[nodiscard]] sim::SimDevice::Mode mode() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_device.mode();
    }

    [[nodiscard]] embrBootState_t sessionState() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_device.session().state;
    }

    [[nodiscard]] uint32_t appVersion() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_device.appVersion();
    }

    [[nodiscard]] int boots() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_device.boots();
    }

    [[nodiscard]] int flashViolations()
    {
        const std::scoped_lock lock(m_mutex);
        return m_device.flash().violations();
    }

    [[nodiscard]] bool isSuspended() const
    {
        const std::scoped_lock lock(m_mutex);
        return m_bSuspended;
    }

    [[nodiscard]] bool sawCommand(
        embr::sim::UsbHostCommand cmd
    ) const
    {
        const std::scoped_lock lock(m_mutex);
        return std::ranges::find(m_commands, cmd) != m_commands.end();
    }

  private:
    void attachDataConnection(
        const std::shared_ptr<embr::link::ITransport> &pConn
    )
    {
        const std::weak_ptr<embr::link::ITransport> weakConn = pConn;
        embr::link::TransportCallbacks              callbacks;
        callbacks.onBytesReceived =
            [this, weakConn](std::span<const uint8_t> data)
        {
            const std::scoped_lock lock(m_mutex);
            const auto             pSelf = weakConn.lock();
            if (!pSelf || pSelf != m_activeData)
            {
                return;
            }
            m_rxBytes.insert(m_rxBytes.end(), data.begin(), data.end());
            m_cv.notify_all();
        };
        callbacks.onDisconnected = [this, weakConn](const std::string &)
        {
            const std::scoped_lock lock(m_mutex);
            const auto             pSelf = weakConn.lock();
            if (pSelf && pSelf == m_activeData)
            {
                m_activeData.reset();
                m_rxBytes.clear();
            }
        };
        pConn->setCallbacks(std::move(callbacks));

        {
            const std::scoped_lock lock(m_mutex);
            if (m_bStop)
            {
                return;
            }
            m_activeData = pConn;
            m_rxBytes.clear();
            m_connections.push_back(pConn);
        }
        (void)pConn->start();
    }

    void attachCommandConnection(
        const std::shared_ptr<embr::link::ITransport> &pConn
    )
    {
        const std::weak_ptr<embr::link::ITransport> weakConn = pConn;
        const auto pLineBuf = std::make_shared<std::string>();
        embr::link::TransportCallbacks callbacks;
        callbacks.onBytesReceived =
            [this, weakConn, pLineBuf](std::span<const uint8_t> data)
        {
            const auto pSelf = weakConn.lock();
            if (!pSelf)
            {
                return;
            }
            for (const uint8_t byte : data)
            {
                const auto ch = static_cast<char>(byte);
                if (ch == '\r')
                {
                    continue;
                }
                if (ch != '\n')
                {
                    pLineBuf->push_back(ch);
                    continue;
                }
                const std::string reply = handleCommandLine(*pLineBuf);
                pLineBuf->clear();
                (void)pSelf->send(
                    std::span<const uint8_t>(
                        reinterpret_cast<const uint8_t *>(reply.data()),
                        reply.size()
                    )
                );
            }
        };
        pConn->setCallbacks(std::move(callbacks));

        {
            const std::scoped_lock lock(m_mutex);
            if (m_bStop)
            {
                return;
            }
            m_connections.push_back(pConn);
        }
        (void)pConn->start();
    }

    std::string handleCommandLine(
        std::string_view line
    )
    {
        const std::scoped_lock lock(m_mutex);
        if (line == "open")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::OpenPort);
        }
        else if (line == "close")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::ClosePort);
        }
        else if (line == "touch")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::Touch);
        }
        else if (line == "suspend")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::Suspend);
        }
        else if (line == "resume")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::Resume);
        }
        else if (line == "reset")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::Reset);
        }
        else if (line == "powercycle")
        {
            applyCommandLocked(embr::sim::UsbHostCommand::PowerCycle);
        }
        m_cv.notify_all();
        return std::string("configured=1 dtr=") + (m_bDtr ? "1" : "0") +
               " suspended=" + (m_bSuspended ? "1" : "0") + "\n";
    }

    void applyCommandLocked(
        embr::sim::UsbHostCommand cmd
    )
    {
        m_commands.push_back(cmd);
        switch (cmd)
        {
            case embr::sim::UsbHostCommand::OpenPort:
                m_bSuspended = false;
                m_bDtr       = true;
                break;
            case embr::sim::UsbHostCommand::ClosePort: m_bDtr = false; break;
            case embr::sim::UsbHostCommand::Suspend: m_bSuspended = true; break;
            case embr::sim::UsbHostCommand::Resume: m_bSuspended = false; break;
            case embr::sim::UsbHostCommand::Touch:
                m_bSuspended = false;
                m_bDtr       = false;
                m_rxBytes.clear();
                (void)m_device.requestBootloader();
                break;
            case embr::sim::UsbHostCommand::Reset:
                m_bSuspended = false;
                m_bDtr       = false;
                m_rxBytes.clear();
                m_device.toHost().clear();
                m_device.reset(EMBR_BOOT_RESET_PIN);
                break;
            case embr::sim::UsbHostCommand::PowerCycle:
                m_bSuspended = false;
                m_bDtr       = false;
                m_rxBytes.clear();
                m_device.powerOn();
                break;
        }
    }

    void tickLoop()
    {
        auto lastTick = std::chrono::steady_clock::now();
        while (true)
        {
            std::vector<uint8_t>                    txOut;
            std::shared_ptr<embr::link::ITransport> pData;
            {
                std::unique_lock lock(m_mutex);
                m_cv.wait_for(
                    lock, std::chrono::milliseconds(1), [this]
                    { return m_bStop || (!m_bSuspended && !m_rxBytes.empty()); }
                );
                if (m_bStop)
                {
                    return;
                }

                const auto now = std::chrono::steady_clock::now();
                const auto elapsedMs =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        now - lastTick
                    )
                        .count();
                lastTick = now;

                const bool bShouldPause =
                    (m_pauseAtBytes > 0U) && !m_bPauseReleased &&
                    (m_device.mode() == sim::SimDevice::Mode::Bootloader) &&
                    (m_device.session().state == EMBR_BOOT_STATE_RECEIVING) &&
                    (m_device.session().progressDone >= m_pauseAtBytes);

                if (bShouldPause && !m_rxBytes.empty())
                {
                    if (!m_bPaused)
                    {
                        m_bPaused = true;
                        m_cv.notify_all();
                    }
                    m_cv.wait(
                        lock, [this] { return m_bStop || m_bPauseReleased; }
                    );
                    lastTick = std::chrono::steady_clock::now();
                    if (m_bStop)
                    {
                        return;
                    }
                }

                if (!m_bSuspended && !m_rxBytes.empty())
                {
                    const std::vector<uint8_t> rx = std::move(m_rxBytes);
                    m_rxBytes.clear();
                    m_device.hostWrite(rx.data(), rx.size());
                }

                const int ticks =
                    static_cast<int>(std::clamp<int64_t>(elapsedMs, 1, 20));
                for (int i = 0; i < ticks; ++i)
                {
                    m_device.tick();
                    if (!m_device.toHost().empty())
                    {
                        break;
                    }
                }

                if (!m_bSuspended && !m_device.toHost().empty() &&
                    m_activeData != nullptr)
                {
                    auto &queue = m_device.toHost();
                    txOut.assign(queue.begin(), queue.end());
                    queue.clear();
                    pData = m_activeData;
                }
            }

            if (pData != nullptr && !txOut.empty())
            {
                (void)pData->send(txOut);
            }
        }
    }

    sim::SimDevice          m_device;
    embr::link::TcpListener m_dataListener;
    embr::link::TcpListener m_cmdListener;

    mutable std::mutex                                   m_mutex;
    std::condition_variable                              m_cv;
    std::shared_ptr<embr::link::ITransport>              m_activeData;
    std::vector<std::shared_ptr<embr::link::ITransport>> m_connections;
    std::vector<uint8_t>                                 m_rxBytes;
    bool                                                 m_bSuspended   = false;
    bool                                                 m_bDtr         = false;
    bool                                                 m_bStop        = false;
    uint32_t                                             m_pauseAtBytes = 0U;
    bool                                                 m_bPaused      = false;
    bool                                   m_bPauseReleased             = false;
    std::vector<embr::sim::UsbHostCommand> m_commands;
    std::thread                            m_tickThread;
};

} // namespace

/* ==== FaultyTransport Tests =============================================== */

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

/* ==== FirmwareBench Tests ================================================= */

TEST(
    BenchTest,
    ListPackagesFiltersAndSortsEmbrFiles
)
{
    const TempDir dir("list");
    const auto    pkgB = dir.writePackage(
        "02-good-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );
    const auto pkgA = dir.writePackage(
        "01-good-1.0.0.embr", makePackage(sim::AppKind::Good, 0x01000000U)
    );
    {
        std::ofstream ignored(dir.path() / "notes.txt");
        ignored << "ignore";
    }
    std::filesystem::create_directories(dir.path() / "folder.embr");

    const auto listed = FirmwareBench::listPackages(dir.path());
    ASSERT_EQ(listed.size(), 2U);
    EXPECT_EQ(listed[0], pkgA);
    EXPECT_EQ(listed[1], pkgB);

    EXPECT_TRUE(
        FirmwareBench::listPackages(dir.path() / "does-not-exist").empty()
    );

    EXPECT_STREQ(updateFaultLabel(UpdateFault::None), "NONE");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::ResetDevice), "RESET");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::PowerCut), "POWER CUT");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::DropLink), "DROP LINK");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::HostSleep), "HOST SLEEPS");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::CorruptFrame), "CORRUPT FRAME");
    EXPECT_STREQ(updateFaultLabel(UpdateFault::CorruptData), "CORRUPT DATA");
}

TEST(
    BenchTest,
    ReadInfoAndRebootModes
)
{
    SimUsbHost sim;
    sim.install(makePackage(sim::AppKind::Good, 0x01000000U), true);
    sim.start(/*bHoldButtonAtBoot=*/true);

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    // A reboot is sent once. This host's server can take longer than the
    // default 500 ms to read a new connection when the machine is busy: on
    // CI, 650 ms passed between accepting one and reading its request.
    ClientOptions options;
    options.responseTimeout = std::chrono::seconds(5);
    bench.setClientOptions(options);

    ASSERT_TRUE(bench.readInfo());
    const BenchState infoState = waitForBenchIdle(bench);
    EXPECT_TRUE(infoState.bResultOk) << infoState.result;
    EXPECT_EQ(infoState.job, "INFO");
    EXPECT_EQ(infoState.result, "BOOTLOADER ANSWERED");
    ASSERT_EQ(infoState.info.size(), 5U);
    EXPECT_NE(infoState.info[0].find("BOOTLOADER 1.0.0"), std::string::npos);
    EXPECT_NE(infoState.info[1].find("REASON button"), std::string::npos);
    EXPECT_NE(infoState.info[2].find("APP 1.0.0"), std::string::npos);
    EXPECT_NE(infoState.info[3].find("CRASHES 0"), std::string::npos);
    EXPECT_NE(infoState.info[4].find("OPTION BYTES"), std::string::npos);
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::OpenPort));

    const int bootsBeforeStay = sim.boots();
    ASSERT_TRUE(bench.reboot(/*bStay=*/true));
    const BenchState stayState = waitForBenchIdle(bench);
    EXPECT_TRUE(stayState.bResultOk) << stayState.result;
    EXPECT_EQ(stayState.job, "REBOOT");
    EXPECT_EQ(stayState.result, "RESTARTING INTO THE BOOTLOADER: OK");
    ASSERT_TRUE(waitUntil([&] { return sim.boots() > bootsBeforeStay; }));
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::Bootloader);

    ASSERT_TRUE(bench.reboot(/*bStay=*/false));
    const BenchState appState = waitForBenchIdle(bench);
    EXPECT_TRUE(appState.bResultOk) << appState.result;
    EXPECT_EQ(appState.result, "RESTARTING INTO THE APP: OK");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x01000000U);
}

TEST(
    BenchTest,
    FullUpdateReportsStagesProgressAndRejectsOverlappingJobs
)
{
    const TempDir dir("full");
    const auto    pkgPath = dir.writePackage(
        "app-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );

    SimUsbHost sim;
    sim.start();
    sim.armPauseAtBytes(static_cast<uint32_t>(kUpdateBodySize / 2U));

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));

    ASSERT_TRUE(sim.waitUntilPaused());
    ASSERT_TRUE(waitUntil(
        [&bench]
        {
            const BenchState st = bench.state();
            return st.bBusy && st.stage == "WRITING" && st.percent > 0 &&
                   st.percent < 100;
        }
    ));

    const BenchState mid = bench.state();
    EXPECT_EQ(mid.job, "UPDATE");
    EXPECT_EQ(mid.stage, "WRITING");
    EXPECT_GT(mid.percent, 0);
    EXPECT_LT(mid.percent, 100);
    EXPECT_FALSE(bench.readInfo());
    EXPECT_FALSE(bench.reboot(false));
    EXPECT_FALSE(bench.update(pkgPath, FaultPlan{}));

    sim.releasePause();
    const BenchState done = waitForBenchIdle(bench);
    EXPECT_TRUE(done.bResultOk) << done.result;
    EXPECT_EQ(done.stage, "DONE");
    EXPECT_EQ(done.percent, 100);
    EXPECT_EQ(done.result, "updated to 2.0.0");

    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    UpdateFromRunningAppUses1200BaudTouch
)
{
    const TempDir dir("touch");
    const auto    pkgPath = dir.writePackage(
        "app-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );

    SimUsbHost sim;
    sim.install(makePackage(sim::AppKind::Good, 0x01000000U), true);
    sim.start(/*bHoldButtonAtBoot=*/false);
    ASSERT_EQ(sim.mode(), sim::SimDevice::Mode::App);

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));
    ASSERT_TRUE(waitUntil([&bench]
                          { return bench.state().stage == "1200 TOUCH"; }));

    const BenchState done = waitForBenchIdle(bench);
    EXPECT_TRUE(done.bResultOk) << done.result;
    EXPECT_EQ(done.result, "updated to 2.0.0");
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::Touch));

    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    UnsignedUpdateShowsConsentPromptAndCompletesOnButtonPress
)
{
    const TempDir dir("consent");
    const auto    pkgPath = dir.writePackage(
        "unsigned-1.2.3.embr",
        makePackage(sim::AppKind::Good, 0x01020003U, std::nullopt)
    );

    SimUsbHost sim;
    sim.start();

    const std::string prompt = "PRESS KNOB TO ACCEPT";
    FirmwareBench     bench(sim.transportSpec(), sim.hostAction(), prompt);
    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));

    ASSERT_TRUE(waitUntil([&bench, &prompt]
                          { return bench.state().stage == prompt; }));
    sim.setButton(true);
    ASSERT_TRUE(waitUntil(
        [&sim] { return sim.sessionState() != EMBR_BOOT_STATE_CONSENT; }
    ));
    sim.setButton(false);

    const BenchState done = waitForBenchIdle(bench);
    EXPECT_TRUE(done.bResultOk) << done.result;
    EXPECT_EQ(done.result, "updated to 1.2.3");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x01020003U);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    FaultResetMidUpdateRecoversByResuming
)
{
    const TempDir dir("reset");
    const auto    pkgPath = dir.writePackage(
        "app-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );

    SimUsbHost sim;
    sim.start();

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    ASSERT_TRUE(bench.update(
        pkgPath, FaultPlan{.fault = UpdateFault::ResetDevice, .atPercent = 50}
    ));
    const BenchState failed = waitForBenchIdle(bench);
    EXPECT_FALSE(failed.bResultOk);
    EXPECT_NE(failed.result.find("AFTER RESET:"), std::string::npos)
        << failed.result;
    EXPECT_NE(failed.result.find("BAD_STATE"), std::string::npos)
        << failed.result;
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::Reset));
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::Bootloader);

    // A follow-up update resumes the partial slot and boots the new app.
    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));
    const BenchState recovered = waitForBenchIdle(bench);
    EXPECT_TRUE(recovered.bResultOk) << recovered.result;
    EXPECT_EQ(recovered.result, "updated to 2.0.0 (RESUMED)");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    FaultPowerCutMidUpdateRecoversByResuming
)
{
    const TempDir dir("powercut");
    const auto    pkgPath = dir.writePackage(
        "app-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );

    SimUsbHost sim;
    sim.start();

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    ASSERT_TRUE(bench.update(
        pkgPath, FaultPlan{.fault = UpdateFault::PowerCut, .atPercent = 50}
    ));
    const BenchState failed = waitForBenchIdle(bench);
    EXPECT_FALSE(failed.bResultOk);
    EXPECT_NE(failed.result.find("AFTER POWER CUT:"), std::string::npos)
        << failed.result;
    EXPECT_NE(failed.result.find("BAD_STATE"), std::string::npos)
        << failed.result;
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::PowerCycle));
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::Bootloader);

    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));
    const BenchState recovered = waitForBenchIdle(bench);
    EXPECT_TRUE(recovered.bResultOk) << recovered.result;
    EXPECT_EQ(recovered.result, "updated to 2.0.0 (RESUMED)");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    FaultHostSleepMidUpdateRecoversAfterWake
)
{
    const TempDir dir("sleep");
    const auto    pkgPath = dir.writePackage(
        "app-2.0.0.embr", makePackage(sim::AppKind::Good, 0x02000000U)
    );

    SimUsbHost sim;
    sim.start();

    FirmwareBench bench(sim.transportSpec(), sim.hostAction());
    ASSERT_TRUE(bench.update(
        pkgPath, FaultPlan{.fault = UpdateFault::HostSleep, .atPercent = 50}
    ));
    const BenchState failed = waitForBenchIdle(bench);
    EXPECT_FALSE(failed.bResultOk);
    EXPECT_NE(failed.result.find("AFTER HOST SLEEPS:"), std::string::npos)
        << failed.result;
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::Suspend));
    EXPECT_TRUE(sim.isSuspended());
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::Bootloader);

    // Starting the next job sends OpenPort, waking the USB host, and resumes.
    ASSERT_TRUE(bench.update(pkgPath, FaultPlan{}));
    const BenchState recovered = waitForBenchIdle(bench);
    EXPECT_TRUE(recovered.bResultOk) << recovered.result;
    EXPECT_FALSE(sim.isSuspended());
    EXPECT_EQ(recovered.result, "updated to 2.0.0 (RESUMED)");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    FaultDropLinkCorruptFrameAndCorruptDataRecover
)
{
    const TempDir dir("transport_faults");
    const auto    pkgV2 = dir.writePackage(
        "app-2.0.0.embr",
        makePackage(
            sim::AppKind::Good, 0x02000000U, testKey(), kUpdateBodySize, 1U
        )
    );
    const auto pkgV21 = dir.writePackage(
        "app-2.1.0.embr",
        makePackage(
            sim::AppKind::Good, 0x02010000U, testKey(), kUpdateBodySize, 2U
        )
    );
    const auto pkgV22 = dir.writePackage(
        "app-2.2.0.embr",
        makePackage(
            sim::AppKind::Good, 0x02020000U, testKey(), kUpdateBodySize, 3U
        )
    );

    SimUsbHost sim;
    sim.start();
    FirmwareBench bench(sim.transportSpec(), sim.hostAction());

    // 1. DropLink mid-write fails immediately and recovers by resuming.
    ASSERT_TRUE(bench.update(
        pkgV2, FaultPlan{.fault = UpdateFault::DropLink, .atPercent = 50}
    ));
    const BenchState dropped = waitForBenchIdle(bench);
    EXPECT_FALSE(dropped.bResultOk);
    EXPECT_NE(dropped.result.find("AFTER DROP LINK:"), std::string::npos)
        << dropped.result;

    ASSERT_TRUE(bench.update(pkgV2, FaultPlan{}));
    const BenchState resumedAfterDrop = waitForBenchIdle(bench);
    EXPECT_TRUE(resumedAfterDrop.bResultOk) << resumedAfterDrop.result;
    EXPECT_EQ(resumedAfterDrop.result, "updated to 2.0.0 (RESUMED)");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02000000U);

    // 2. CorruptFrame damages one frame CRC; the client retries and succeeds.
    sim.resetWithButton();
    ASSERT_TRUE(bench.update(
        pkgV21, FaultPlan{.fault = UpdateFault::CorruptFrame, .atPercent = 50}
    ));
    const BenchState afterFrame = waitForBenchIdle(bench);
    EXPECT_TRUE(afterFrame.bResultOk) << afterFrame.result;
    EXPECT_EQ(afterFrame.result, "AFTER CORRUPT FRAME: updated to 2.1.0");
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02010000U);

    // 3. CorruptData alters one byte in a valid frame; FINISH rejects the hash,
    //    and a follow-up update restarts cleanly and boots the new app.
    sim.resetWithButton();
    ASSERT_TRUE(bench.update(
        pkgV22, FaultPlan{.fault = UpdateFault::CorruptData, .atPercent = 50}
    ));
    const BenchState afterData = waitForBenchIdle(bench);
    EXPECT_FALSE(afterData.bResultOk);
    EXPECT_NE(afterData.result.find("AFTER CORRUPT DATA:"), std::string::npos)
        << afterData.result;
    EXPECT_NE(afterData.result.find("HASH_MISMATCH"), std::string::npos)
        << afterData.result;
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::Bootloader);

    ASSERT_TRUE(bench.update(pkgV22, FaultPlan{}));
    const BenchState recoveredData = waitForBenchIdle(bench);
    EXPECT_TRUE(recoveredData.bResultOk) << recoveredData.result;
    ASSERT_TRUE(waitUntil([&]
                          { return sim.mode() == sim::SimDevice::Mode::App; }));
    EXPECT_EQ(sim.appVersion(), 0x02020000U);
    EXPECT_EQ(sim.flashViolations(), 0);
}

TEST(
    BenchTest,
    ErrorsAndSkipHostChecksReportFailureCleanly
)
{
    const TempDir dir("errors");
    const auto    wrongBoardPkg = dir.writePackage(
        "wrong-board.embr", makePackage(
                                sim::AppKind::Good, 0x01000000U, testKey(),
                                kUpdateBodySize, 0U, EMBR_REF_BOARD_ID + 1U
                            )
    );

    SimUsbHost sim;
    sim.start();
    FirmwareBench bench(sim.transportSpec(), sim.hostAction());

    // Missing package throws inside worker and finishes cleanly with an error.
    ASSERT_TRUE(bench.update(dir.path() / "missing.embr", FaultPlan{}));
    const BenchState missing = waitForBenchIdle(bench);
    EXPECT_FALSE(missing.bResultOk);
    EXPECT_FALSE(missing.result.empty());

    // Skipping host checks lets the device refuse BEGIN before Writing begins.
    ASSERT_TRUE(bench.update(
        wrongBoardPkg, FaultPlan{
                           .fault           = UpdateFault::ResetDevice,
                           .atPercent       = 50,
                           .bSkipHostChecks = true,
                       }
    ));
    const BenchState refused = waitForBenchIdle(bench);
    EXPECT_FALSE(refused.bResultOk);
    EXPECT_NE(refused.result.find("WITHOUT RESET:"), std::string::npos)
        << refused.result;
    EXPECT_NE(refused.result.find("WRONG_BOARD"), std::string::npos)
        << refused.result;
    EXPECT_FALSE(sim.sawCommand(embr::sim::UsbHostCommand::Reset));

    // An unreachable endpoint fails cleanly inside start()'s catch handler.
    FirmwareBench badBench("tcp:127.0.0.1:1", [](embr::sim::UsbHostCommand) {});
    ASSERT_TRUE(badBench.readInfo());
    const BenchState bad = waitForBenchIdle(badBench);
    EXPECT_FALSE(bad.bResultOk);
    EXPECT_FALSE(bad.result.empty());
}

TEST(
    BenchTest,
    BenchHostDrivesFullUpdateOverUsbHostLink
)
{
    const TempDir dir("bench_host");
    (void)dir.writePackage(
        "01-good-3.0.0.embr", makePackage(sim::AppKind::Good, 0x03000000U)
    );

    SimUsbHost sim;
    sim.start();

    BenchHostConfig cfg;
    cfg.host           = "127.0.0.1";
    cfg.usbCommandPort = sim.commandPort();
    cfg.usbDataPort    = sim.dataPort();
    cfg.packageDir     = dir.path();
    cfg.sidebarArea = embr::sim::PanelRect{.x = 0, .y = 0, .w = 300, .h = 600};

    BenchHost host(cfg);
    host.start();

    const auto isStartEnabled = [&host]
    {
        const auto widgets = host.widgets();
        return std::ranges::any_of(
            widgets, [](const SidebarWidget &w)
            { return w.action == SidebarAction::StartUpdate && w.bEnabled; }
        );
    };
    ASSERT_TRUE(waitUntil(isStartEnabled));

    EXPECT_TRUE(host.execute(SidebarAction::StartUpdate, 0U).empty());
    ASSERT_TRUE(waitUntil(
        [&sim]
        {
            return sim.mode() == sim::SimDevice::Mode::App &&
                   sim.appVersion() == 0x03000000U;
        }
    ));
    ASSERT_TRUE(waitUntil(isStartEnabled));
    EXPECT_TRUE(sim.sawCommand(embr::sim::UsbHostCommand::OpenPort));

    host.stop();
    sim.advanceMs(600U);
    EXPECT_EQ(sim.mode(), sim::SimDevice::Mode::App);
    EXPECT_EQ(sim.flashViolations(), 0);
}
