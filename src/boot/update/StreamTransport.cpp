/**
 * @file StreamTransport.cpp
 * @ingroup embr_boot_update
 * @brief Serial and TCP byte streams on Embr Link, read with timeouts.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/StreamTransport.h>

#include <embr/boot/update/LinkByteTransport.h>
#include <embr/link/serial/SerialTouch.h>
#include <embr/link/serial/SerialTransport.h>
#include <embr/link/transport/TcpClientTransport.h>

/* ==== Standard Library Includes =========================================== */
#include <charconv>
#include <memory>
#include <string_view>
#include <system_error>

namespace embr::boot
{

/* ==== Forward Declarations ================================================ */

namespace
{

constexpr std::string_view kTcpPrefix = "tcp:";

/** @brief A TCP client for `HOST:PORT`, which doesn't reconnect. */
std::shared_ptr<embr::link::ITransport>
openTcp
(
    const std::string &spec
)
{
    const std::string rest  = spec.substr(kTcpPrefix.size());
    const size_t      colon = rest.rfind(':');
    if (colon == std::string::npos)
    {
        throw TransportClosed("expected tcp:HOST:PORT");
    }
    const std::string portText = rest.substr(colon + 1);
    uint16_t          port     = 0;
    const auto [end, ec]       = std::from_chars(
        portText.data(), portText.data() + portText.size(), port
    );
    if ((ec != std::errc()) || (end != portText.data() + portText.size()) ||
        (port == 0))
    {
        throw TransportClosed("expected tcp:HOST:PORT, got " + spec);
    }
    return std::make_shared<embr::link::TcpClientTransport>(
        rest.substr(0, colon), port, false
    );
}

} // namespace

/** @brief The link and its blocking reader. */
struct StreamTransport::Impl
{
    std::unique_ptr<LinkByteTransport> pStream;
};

/* ==== Public Function Implementations ===================================== */

StreamTransport::StreamTransport
(
    std::unique_ptr<Impl> pImpl
)
: m_pImpl(std::move(pImpl))
{
}

StreamTransport::~StreamTransport() = default;

std::unique_ptr<StreamTransport>
StreamTransport::open
(
    const std::string &spec
)
{
    std::shared_ptr<embr::link::ITransport> pLink;
    if (spec.starts_with(kTcpPrefix))
    {
        pLink = openTcp(spec);
    }
    else
    {
        embr::link::SerialConfig config;
        config.port           = spec;
        config.bAutoReconnect = false;
        pLink =
            std::make_shared<embr::link::SerialTransport>(std::move(config));
    }
    auto pImpl     = std::make_unique<Impl>();
    pImpl->pStream = std::make_unique<LinkByteTransport>(std::move(pLink));
    return std::unique_ptr<StreamTransport>(
        new StreamTransport(std::move(pImpl))
    );
}

void
StreamTransport::touch1200
(
    const std::string &port
)
{
    const embr::link::SerialTouchResult result =
        embr::link::touchSerialPort(port);
    if (result != embr::link::SerialTouchResult::Touched)
    {
        throw TransportClosed(
            "cannot touch " + port + ": " +
            embr::link::serialTouchResultName(result)
        );
    }
}

void
StreamTransport::write
(
    std::span<const uint8_t> data
)
{
    m_pImpl->pStream->write(data);
}

size_t
StreamTransport::read
(
    std::span<uint8_t>        buffer,
    std::chrono::milliseconds timeout
)
{
    return m_pImpl->pStream->read(buffer, timeout);
}

void
StreamTransport::sleep
(
    std::chrono::milliseconds duration
)
{
    m_pImpl->pStream->sleep(duration);
}

} // namespace embr::boot
