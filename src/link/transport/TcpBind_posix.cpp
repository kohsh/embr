/**
 * @file TcpBind_posix.cpp
 * @ingroup embr_link_transport
 * @brief A closed port waits a while before it is free, except for this.
 */

/* ==== Application Includes ================================================ */
#include "TcpBind.h"

namespace embr::link
{

/* ==== Function Implementations ============================================ */

void
setListenOptions
(
    asio::ip::tcp::acceptor &acceptor,
    asio::error_code        &ec
)
{
    acceptor.set_option(asio::socket_base::reuse_address(true), ec);
}

} // namespace embr::link
