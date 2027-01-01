/**
 * @file ToolRunnerTest.cpp
 * @brief Unit tests for ToolRunner: resolvePort, openWithRetry, hooks,
 *        dispatch, error handling, and --emulator-clock / --answer-times.
 */

/* ==== Application Includes ================================================ */
#include "ToolRunner.h"
#include "RefBoard.h"

#include "ToolCommands.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>
#include <embr/boot/sim/SimDevice.h>
#include <embr/boot/sim/TcpSimServer.h>
#include <embr/boot/update/PackageBuilder.h>
#include <embr/reference/blackpill/board.h>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace embr::boot::tool
{

namespace
{

using embr::boot::tool::test::refAppBody;
using embr::boot::tool::test::refBoardOptions;

struct FakeClockEnv
{
    std::chrono::steady_clock::time_point now;
    int                                   sleeps = 0;
    std::ostringstream                    out;
    std::ostringstream                    err;

    ToolHooks hooks()
    {
        ToolHooks h;
        h.now = [this]
        {
            return now;
        };
        h.sleep = [this](std::chrono::milliseconds d)
        {
            ++sleeps;
            now += d;
        };
        h.pOut = &out;
        h.pErr = &err;
        return h;
    }
};

int
runArgs
(
    std::initializer_list<const char *> args,
    const ToolHooks                    &hooks
)
{
    std::vector<const char *> argv;
    argv.push_back("embr_boot_tool");
    argv.insert(argv.end(), args.begin(), args.end());
    return runTool(static_cast<int>(argv.size()), argv.data(), hooks);
}

/** @brief Loopback TCP clock server that increments time_us on every query. */
class SteppingClockServer
{
  public:
    SteppingClockServer()
    : m_acceptor(
          m_io,
          asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0)
      ),
      m_port(m_acceptor.local_endpoint().port())
    {
        m_thread = std::thread([this] { serve(); });
    }

    ~SteppingClockServer()
    {
        m_bStop = true;
        asio::error_code ec;
        m_acceptor.close(ec);
        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    [[nodiscard]] std::string spec() const
    {
        return "tcp:127.0.0.1:" + std::to_string(m_port);
    }

  private:
    void serve()
    {
        asio::ip::tcp::socket socket(m_io);
        asio::error_code      ec;
        m_acceptor.accept(socket, ec);
        if (ec)
        {
            return;
        }
        asio::streambuf buf;
        uint64_t        us = 1000;
        while (!m_bStop)
        {
            asio::read_until(socket, buf, '\n', ec);
            if (ec)
            {
                return;
            }
            std::istream is(&buf);
            std::string  line;
            std::getline(is, line);
            const std::string reply  = "time_us=" + std::to_string(us) + "\n";
            us                      += 250;
            asio::write(socket, asio::buffer(reply), ec);
            if (ec)
            {
                return;
            }
        }
    }

    std::atomic<bool>       m_bStop{false};
    asio::io_context        m_io;
    asio::ip::tcp::acceptor m_acceptor;
    uint16_t                m_port = 0;
    std::thread             m_thread;
};

TEST(
    ToolRunner,
    ResolvePortExplicitRetryAndErrors
)
{
    FakeClockEnv env;
    auto         hooks = env.hooks();

    EXPECT_EQ(
        resolvePort("COM9", embr::link::SerialMatchCriteria{}, 1000, hooks),
        "COM9"
    );

    EXPECT_THROW(
        (void)resolvePort("", embr::link::SerialMatchCriteria{}, 1000, hooks),
        std::runtime_error
    );

    int calls              = 0;
    hooks.detectSerialPort = [&](
                                 const embr::link::SerialMatchCriteria &
                             ) -> std::optional<embr::link::SerialPortInfo>
    {
        if (++calls < 3)
        {
            return std::nullopt;
        }
        embr::link::SerialPortInfo info;
        info.port = "COM12";
        return info;
    };
    embr::link::SerialMatchCriteria criteria;
    criteria.product = "Embr";
    EXPECT_EQ(resolvePort("", criteria, 1000, hooks), "COM12");
    EXPECT_EQ(calls, 3);
    EXPECT_EQ(env.sleeps, 2);
    EXPECT_EQ(env.out.str(), "port=COM12\n");

    hooks.detectSerialPort = [](
                                 const embr::link::SerialMatchCriteria &
                             ) -> std::optional<embr::link::SerialPortInfo>
    {
        return std::nullopt;
    };
    EXPECT_THROW(
        (void)resolvePort("", criteria, 400, hooks), std::runtime_error
    );
}

TEST(
    ToolRunner,
    OpenWithRetrySucceedsAfterTransientFailureAndGivesUpAtDeadline
)
{
    FakeClockEnv env;
    auto         hooks = env.hooks();

    sim::SimDevice device(refBoardOptions());
    device.powerOn();

    int attempts = 0;
    hooks.openTransport =
        [&](const std::string &) -> std::unique_ptr<ByteTransport>
    {
        if (++attempts < 3)
        {
            throw TransportClosed("busy");
        }
        return std::make_unique<sim::SimTransport>(device);
    };
    const auto pTransport = openWithRetry("sim:0", 1000, hooks);
    ASSERT_NE(pTransport, nullptr);
    EXPECT_EQ(attempts, 3);
    EXPECT_EQ(env.sleeps, 2);

    hooks.openTransport =
        [](const std::string &) -> std::unique_ptr<ByteTransport>
    {
        throw TransportClosed("offline");
    };
    EXPECT_THROW((void)openWithRetry("sim:0", 400, hooks), TransportClosed);
}

TEST(
    ToolRunner,
    EnterCommandAndErrorHandling
)
{
    FakeClockEnv env;
    auto         hooks = env.hooks();

    std::string touched;
    hooks.touch1200 = [&](const std::string &port)
    {
        touched = port;
    };

    EXPECT_EQ(runArgs({"enter", "--port", "COM7"}, hooks), 0);
    EXPECT_EQ(touched, "COM7");
    EXPECT_EQ(env.out.str(), "result=ok\n");
    EXPECT_TRUE(env.err.str().empty());

    // std::exception failure prints both stderr and stdout result=error.
    FakeClockEnv failEnv;
    auto         failHooks = failEnv.hooks();
    failHooks.touch1200    = [](const std::string &)
    {
        throw TransportClosed("port held");
    };
    EXPECT_EQ(runArgs({"enter", "--port", "COM7"}, failHooks), 1);
    EXPECT_NE(failEnv.err.str().find("error: port held"), std::string::npos);
    EXPECT_NE(
        failEnv.out.str().find("result=error message=\"port held\""),
        std::string::npos
    );

    // Non-std::exception failure hits catch (...).
    FakeClockEnv unexpectedEnv;
    auto         unexpectedHooks = unexpectedEnv.hooks();
    unexpectedHooks.touch1200    = [](const std::string &)
    {
        throw 42; // NOLINT(bugprone-std-exception-baseclass)
    };
    EXPECT_EQ(runArgs({"enter", "--port", "COM7"}, unexpectedHooks), 1);
    EXPECT_EQ(unexpectedEnv.err.str(), "error: unexpected failure\n");
}

TEST(
    ToolRunner,
    DispatchesAllCommandsWithHooksAndEmulatorClock
)
{
    const auto dir =
        std::filesystem::temp_directory_path() / "embr_boot_tool_runner_test";
    std::filesystem::create_directories(dir);
    const auto keyPath   = dir / "runner.key";
    const auto binPath   = dir / "runner.bin";
    const auto pkgPath   = dir / "runner.embr";
    const auto timesPath = dir / "answer_times.txt";
    std::filesystem::remove(timesPath);

    const auto body = refAppBody(2048, sim::AppKind::Good, 5);
    writeFile(binPath.string(), body);

    // keygen -> pubkey -> pack -> inspect via runTool
    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs({"keygen", "--out", keyPath.string().c_str()}, env.hooks()),
            0
        );
    }
    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs({"pubkey", "--key", keyPath.string().c_str()}, env.hooks()),
            0
        );
        EXPECT_NE(env.out.str().find("public_key="), std::string::npos);
    }
    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs(
                {"pack", "--in", binPath.string().c_str(), "--out",
                 pkgPath.string().c_str(), "--key", keyPath.string().c_str(),
                 "--version", "1.4.0", "--board-id", "0x0F411E01",
                 "--load-address", "0x08010200"},
                env.hooks()
            ),
            0
        );
    }
    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs(
                {"inspect", pkgPath.string().c_str(), "--key",
                 keyPath.string().c_str()},
                env.hooks()
            ),
            0
        );
        EXPECT_NE(env.out.str().find("signature=valid"), std::string::npos);
    }

    // info with --emulator-clock and --answer-times, update, and reboot
    sim::SimDevice::Options devOpts = refBoardOptions();
    devOpts.keys.emplace_back(
        0, SigningKey::fromSeedHex(readText(keyPath.string())).publicKey
    );
    sim::SimDevice device(devOpts);
    device.powerOn();
    const SteppingClockServer clockServer;
    const std::string         clockSpec = clockServer.spec();

    const auto makeDeviceHooks = [&](FakeClockEnv &env)
    {
        auto h = env.hooks();
        h.openTransport =
            [&](const std::string &) -> std::unique_ptr<ByteTransport>
        {
            return std::make_unique<sim::SimTransport>(device);
        };
        return h;
    };

    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs(
                {"info", "--port", "sim:0", "--emulator-clock",
                 clockSpec.c_str(), "--answer-times",
                 timesPath.string().c_str()},
                makeDeviceHooks(env)
            ),
            0
        );
        EXPECT_NE(env.out.str().find("board_id=0xf411e01"), std::string::npos);
    }
    {
        const std::ifstream in(timesPath);
        std::ostringstream  ss;
        ss << in.rdbuf();
        EXPECT_NE(ss.str().find("command=1 answers=1"), std::string::npos);
    }

    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs(
                {"update", pkgPath.string().c_str(), "--port", "sim:0",
                 "--no-reboot"},
                makeDeviceHooks(env)
            ),
            0
        );
        EXPECT_NE(env.out.str().find("result=ok"), std::string::npos);
    }

    {
        FakeClockEnv env;
        EXPECT_EQ(
            runArgs(
                {"reboot", "--port", "sim:0", "--stay"}, makeDeviceHooks(env)
            ),
            0
        );
        EXPECT_EQ(env.out.str(), "status=OK\n");
    }

    // Parse error and help via runTool
    {
        FakeClockEnv env;
        EXPECT_NE(runArgs({"unknown_cmd"}, env.hooks()), 0);
        EXPECT_FALSE(env.err.str().empty());
    }
    {
        FakeClockEnv env;
        EXPECT_EQ(runArgs({"--help"}, env.hooks()), 0);
        EXPECT_NE(env.out.str().find("keygen"), std::string::npos);
    }

    // Default hooks smoke check
    const auto def = defaultToolHooks();
    EXPECT_TRUE(static_cast<bool>(def.detectSerialPort));
    EXPECT_TRUE(static_cast<bool>(def.openTransport));
    EXPECT_TRUE(static_cast<bool>(def.touch1200));
    EXPECT_TRUE(static_cast<bool>(def.sleep));
    EXPECT_TRUE(static_cast<bool>(def.now));
    def.sleep(std::chrono::milliseconds(0));
    (void)def.now();

    std::filesystem::remove(keyPath);
    std::filesystem::remove(binPath);
    std::filesystem::remove(pkgPath);
    std::filesystem::remove(timesPath);
}

} // namespace

} // namespace embr::boot::tool
