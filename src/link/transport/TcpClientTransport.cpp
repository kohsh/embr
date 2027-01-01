/**
 * @file TcpClientTransport.cpp
 * @brief Standalone Asio TCP client transport with auto-reconnect and manual
 * drop/reconnect.
 */

/* ==== Application Includes ================================================ */
#include <embr/link/transport/TcpClientTransport.h>

#include "TcpStreamSession.h"

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <utility>

namespace embr::link
{

/* ==== Internal Types ====================================================== */

struct TcpClientTransport::Impl
{
    std::string               host;
    uint16_t                  port           = 0U;
    bool                      bAutoReconnect = false;
    std::chrono::milliseconds reconnectInterval =
        std::chrono::milliseconds(500);

    // Declared first so it outlives the resolver and timer bound to its
    // io_context.
    TcpStreamSession        session{"server disconnected"};
    asio::ip::tcp::resolver resolver{session.io()};
    asio::steady_timer      reconnectTimer{session.io()};
    // The attempt under way, if any. Each has a socket of its own, so that
    // one given up can't touch the next.
    std::shared_ptr<asio::ip::tcp::socket> pAttempt;
    bool                                   bManualPause = false;

    Impl(
        std::string               h,
        uint16_t                  p,
        bool                      bReconnect,
        std::chrono::milliseconds interval
    );

    void cancelPendingConnect();
    void scheduleReconnect();
    void handleDisconnect(const std::string &reason, bool bAllowReconnect);
    void connectFailed(const asio::error_code &ec);
    void onConnectComplete(
        const std::shared_ptr<asio::ip::tcp::socket> &pSocket,
        const asio::error_code                       &ec
    );
    void doConnect();
};

/* ==== Public Function Implementations ===================================== */

TcpClientTransport::TcpClientTransport
(
    std::string               host,
    uint16_t                  port,
    bool                      bAutoReconnect,
    std::chrono::milliseconds reconnectInterval
)
: m_pImpl(
      std::make_unique<Impl>(
          std::move(host),
          port,
          bAutoReconnect,
          reconnectInterval
      )
  )
{
}

TcpClientTransport::~TcpClientTransport()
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

void
TcpClientTransport::setCallbacks
(
    TransportCallbacks callbacks
)
{
    m_pImpl->session.setCallbacks(std::move(callbacks));
}

bool
TcpClientTransport::start()
{
    if (m_pImpl->session.isRunning())
    {
        return true;
    }

    if (!m_pImpl->session.prepareStart())
    {
        return false;
    }
    m_pImpl->bManualPause = false;

    asio::post(m_pImpl->session.io(), [this] { m_pImpl->doConnect(); });
    m_pImpl->session.launchIoThread();
    return true;
}

void
TcpClientTransport::stop()
{
    m_pImpl->session.stop([this] { m_pImpl->cancelPendingConnect(); });
}

bool
TcpClientTransport::send
(
    std::span<const uint8_t> data
)
{
    return m_pImpl->session.send(data);
}

void
TcpClientTransport::flush
(
    std::chrono::milliseconds timeout
)
{
    m_pImpl->session.flush(timeout);
}

bool
TcpClientTransport::isConnected() const
{
    return m_pImpl->session.isConnected();
}

std::string
TcpClientTransport::endpointDescription() const
{
    return "tcp://" + m_pImpl->host + ":" + std::to_string(m_pImpl->port);
}

void
TcpClientTransport::disconnect()
{
    if (!m_pImpl->session.isRunning())
    {
        return;
    }

    asio::post(
        m_pImpl->session.io(),
        [this]
        {
            m_pImpl->bManualPause = true;
            m_pImpl->cancelPendingConnect();
            m_pImpl->handleDisconnect("manual disconnect", false);
        }
    );
}

void
TcpClientTransport::reconnect()
{
    if (!m_pImpl->session.isRunning())
    {
        return;
    }

    asio::post(
        m_pImpl->session.io(),
        [this]
        {
            m_pImpl->bManualPause = false;
            if (m_pImpl->session.isConnected())
            {
                m_pImpl->handleDisconnect("reconnecting", false);
            }
            m_pImpl->doConnect();
        }
    );
}

/* ==== Private Function Implementations ==================================== */

TcpClientTransport::Impl::Impl
(
    std::string               h,
    uint16_t                  p,
    bool                      bReconnect,
    std::chrono::milliseconds interval
)
: host(std::move(h)), port(p), bAutoReconnect(bReconnect),
  reconnectInterval(interval)
{
    session.setLinkLostHandler([this](const std::string &reason)
                               { handleDisconnect(reason, !bManualPause); });
}

void
TcpClientTransport::Impl::cancelPendingConnect()
{
    resolver.cancel();
    reconnectTimer.cancel();
    if (pAttempt)
    {
        asio::error_code ec;
        pAttempt->close(ec);
        pAttempt.reset();
    }
}

void
TcpClientTransport::Impl::scheduleReconnect()
{
    if (session.isStopping() || !bAutoReconnect || bManualPause)
    {
        return;
    }

    reconnectTimer.expires_after(reconnectInterval);
    reconnectTimer.async_wait(
        [this](const asio::error_code &ec)
        {
            if (ec || session.isStopping() || bManualPause)
            {
                return;
            }
            doConnect();
        }
    );
}

void
TcpClientTransport::Impl::handleDisconnect
(
    const std::string &reason,
    bool               bAllowReconnect
)
{
    (void)session.closeConnection(reason);

    if (bAllowReconnect)
    {
        scheduleReconnect();
    }
}

void
TcpClientTransport::Impl::connectFailed
(
    const asio::error_code &ec
)
{
    if (bAutoReconnect)
    {
        scheduleReconnect();
        return;
    }
    const auto cb = session.copyCallbacks();
    if (cb.onDisconnected)
    {
        cb.onDisconnected(ec.message());
    }
}

void
TcpClientTransport::Impl::onConnectComplete
(
    const std::shared_ptr<asio::ip::tcp::socket> &pSocket,
    const asio::error_code                       &ec
)
{
    if (pSocket != pAttempt)
    {
        return; // given up, perhaps for a newer attempt
    }
    pAttempt.reset();
    if (session.isStopping())
    {
        return;
    }
    if (ec)
    {
        connectFailed(ec);
        return;
    }
    session.socket() = std::move(*pSocket);
    session.attachConnectedSocket();
}

void
TcpClientTransport::Impl::doConnect()
{
    if (session.isStopping() || session.isConnected())
    {
        return;
    }
    cancelPendingConnect();

    const auto pSocket = std::make_shared<asio::ip::tcp::socket>(session.io());
    pAttempt           = pSocket;

    // Fast path for IP literals (e.g. "127.0.0.1", "::1") — avoids DNS/mDNS
    // lookup and calls async_connect directly without building an endpoint
    // vector.
    asio::error_code addrEc;
    const auto       addr = asio::ip::make_address(host, addrEc);
    if (!addrEc)
    {
        const asio::ip::tcp::endpoint ep(addr, port);
        pSocket->async_connect(
            ep, [this, pSocket](const asio::error_code &ec)
            { onConnectComplete(pSocket, ec); }
        );
        return;
    }

    resolver.async_resolve(
        host, std::to_string(port),
        [this, pSocket](
            const asio::error_code                      &ec,
            const asio::ip::tcp::resolver::results_type &results
        )
        {
            if (ec || (pSocket != pAttempt))
            {
                onConnectComplete(pSocket, ec);
                return;
            }

            asio::async_connect(
                *pSocket, results,
                [this, pSocket](
                    const asio::error_code &connEc,
                    const asio::ip::tcp::endpoint & /*ep*/
                ) { onConnectComplete(pSocket, connEc); }
            );
        }
    );
}

} // namespace embr::link
