/**
 * @file TcpBind.h
 * @ingroup embr_link_transport
 * @brief Opens a TCP port for listening, for the listener and the server.
 */

#pragma once

/* ==== Library Includes ==================================================== */
#include <asio.hpp>

namespace embr::link
{

/* ==== Function Prototypes ================================================= */

/**
 * @brief Sets what lets a restarted server have its port back at once, while a
 *        port that another program listens on stays refused.
 *
 * macOS and Linux need `SO_REUSEADDR` for that. Windows must not have it: it
 * lets two programs listen on one port there, and either may get a connection.
 */
void setListenOptions(asio::ip::tcp::acceptor &acceptor, asio::error_code &ec);

/** @brief Opens @p acceptor on @p endpoint and listens; @p ec says why not. */
inline void
listenOn(
    asio::ip::tcp::acceptor       &acceptor,
    const asio::ip::tcp::endpoint &endpoint,
    asio::error_code              &ec
)
{
    acceptor.open(endpoint.protocol(), ec);
    if (!ec)
    {
        setListenOptions(acceptor, ec);
    }
    if (!ec)
    {
        acceptor.bind(endpoint, ec);
    }
    if (!ec)
    {
        acceptor.listen(asio::socket_base::max_listen_connections, ec);
    }
}

} // namespace embr::link
