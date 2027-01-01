/**
 * @file EmulatorClockTest.cpp
 * @brief Unit tests for EmulatorClock (TCP and injected transport paths).
 */

/* ==== Application Includes ================================================ */
#include "EmulatorClock.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace embr::boot::tool
{

namespace
{

class ScriptedTransport : public ByteTransport
{
  public:
    explicit ScriptedTransport(
        std::deque<std::string> initialChunks,
        bool                    bThrow = false
    )
    : chunks(std::move(initialChunks)), bThrowOnRead(bThrow)
    {
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        written.append(
            reinterpret_cast<const char *>(data.data()), data.size()
        );
    }

    size_t read(
        std::span<uint8_t> buffer,
        std::chrono::milliseconds /*timeout*/
    ) override
    {
        if (bThrowOnRead)
        {
            throw TransportClosed("peer closed");
        }
        if (chunks.empty())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return 0;
        }
        const std::string chunk = std::move(chunks.front());
        chunks.pop_front();
        const size_t n = std::min(buffer.size(), chunk.size());
        std::copy_n(chunk.data(), n, reinterpret_cast<char *>(buffer.data()));
        return n;
    }

    void sleep(
        std::chrono::milliseconds /*duration*/
    ) override
    {
    }

    std::string             written;
    std::deque<std::string> chunks;
    bool                    bThrowOnRead = false;
};

/** @brief Tiny loopback TCP server that serves scripted clock replies. */
class FakeClockServer
{
  public:
    explicit FakeClockServer(
        std::vector<std::string> replies
    )
    : m_replies(std::move(replies)),
      m_acceptor(
          m_io,
          asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0)
      ),
      m_port(m_acceptor.local_endpoint().port())
    {
        m_thread = std::thread([this] { serve(); });
    }

    ~FakeClockServer()
    {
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

    [[nodiscard]] std::vector<std::string> requests() const
    {
        return m_requests;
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
        asio::streambuf reqBuf;
        for (const auto &reply : m_replies)
        {
            asio::read_until(socket, reqBuf, '\n', ec);
            if (ec)
            {
                return;
            }
            std::istream is(&reqBuf);
            std::string  line;
            std::getline(is, line);
            m_requests.push_back(line);
            asio::write(socket, asio::buffer(reply), ec);
            if (ec)
            {
                return;
            }
        }
    }

    std::vector<std::string> m_replies;
    std::vector<std::string> m_requests;
    asio::io_context         m_io;
    asio::ip::tcp::acceptor  m_acceptor;
    uint16_t                 m_port = 0;
    std::thread              m_thread;
};

TEST(
    EmulatorClock,
    ReadsMultipleTimesOverRealTcp
)
{
    const FakeClockServer server(
        {"time_us=0\n", "time_us=123456\r\n", "time_us=9876543210\n"}
    );

    EmulatorClock clock(server.spec());
    EXPECT_EQ(clock(), std::chrono::microseconds(0));
    EXPECT_EQ(clock(), std::chrono::microseconds(123456));
    EXPECT_EQ(clock(), std::chrono::microseconds(9876543210LL));
}

TEST(
    EmulatorClock,
    HandlesChunkedLineAndChecksQuestion
)
{
    auto pTransport = std::make_unique<ScriptedTransport>(
        std::deque<std::string>{"time_", "us=42", "\n"}
    );
    const auto   *pRaw = pTransport.get();
    EmulatorClock clock(std::move(pTransport), "tcp:test:1");

    EXPECT_EQ(clock(), std::chrono::microseconds(42));
    EXPECT_EQ(pRaw->written, "time\n");
}

TEST(
    EmulatorClock,
    RejectsBadReplies
)
{
    for (const std::string &bad :
         {"wrong=123\n", "time_us=\n", "time_us=123abc\n", "time_us=-5\n"})
    {
        auto pTransport =
            std::make_unique<ScriptedTransport>(std::deque<std::string>{bad});
        EmulatorClock clock(std::move(pTransport), "tcp:test:1");
        EXPECT_THROW((void)clock(), TransportClosed) << "reply: " << bad;
    }
}

TEST(
    EmulatorClock,
    TimesOutWhenNoAnswerArrives
)
{
    auto pTransport =
        std::make_unique<ScriptedTransport>(std::deque<std::string>{});
    EmulatorClock clock(
        std::move(pTransport), "tcp:test:1", std::chrono::milliseconds(15)
    );
    EXPECT_THROW((void)clock(), TransportClosed);
}

TEST(
    EmulatorClock,
    PropagatesClosedTransportAndBadSpec
)
{
    auto pTransport =
        std::make_unique<ScriptedTransport>(std::deque<std::string>{}, true);
    EmulatorClock clock(std::move(pTransport), "tcp:test:1");
    EXPECT_THROW((void)clock(), TransportClosed);

    EXPECT_THROW((void)EmulatorClock("tcp:invalid"), TransportClosed);
}

} // namespace

} // namespace embr::boot::tool
