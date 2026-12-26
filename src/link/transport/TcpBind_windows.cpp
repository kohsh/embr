/**
 * @file TcpBind_windows.cpp
 * @ingroup embr_link_transport
 * @brief Windows frees a closed port at once and needs no option.
 */

/* ==== Application Includes ================================================ */
#include "TcpBind.h"

namespace embr::link
{

/* ==== Function Implementations ============================================ */

void
setListenOptions
(
    asio::ip::tcp::acceptor & /*acceptor*/,
    asio::error_code &ec
)
{
    ec.clear();
}

} // namespace embr::link
