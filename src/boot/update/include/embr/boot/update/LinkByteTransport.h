/**
 * @file LinkByteTransport.h
 * @ingroup embr_boot_update
 * @brief A ByteTransport over any `embr::link::ITransport`.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/update/ByteTransport.h>
#include <embr/link/transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace embr::boot
{

/**
 * @brief Blocking reads and writes over an asynchronous link transport, so
 *        the updater runs over the same serial and TCP streams as the host
 *        apps (`embr::link::SerialTransport`,
 *        `embr::link::TcpClientTransport`).
 *
 * Incoming bytes are buffered from the moment the link connects; `read()`
 * takes them with a timeout. Once the link drops, reads and writes throw
 * `TransportClosed` with its reason.
 * @since boot_update 1.1.0
 */
class LinkByteTransport : public ByteTransport
{
  public:
    /**
     * @brief Starts @p pLink and waits for it to connect.
     * @param pLink          A stopped transport that doesn't reconnect by
     *                       itself; this object starts and stops it.
     * @param connectTimeout How long to wait for the link to come up.
     * @throws TransportClosed when it doesn't start, reports a failure, or
     *         isn't up within @p connectTimeout.
     */
    explicit LinkByteTransport(
        std::shared_ptr<embr::link::ITransport> pLink,
        std::chrono::milliseconds connectTimeout = std::chrono::seconds(5)
    );

    /** @brief Stops the link. */
    ~LinkByteTransport() override;

    LinkByteTransport(const LinkByteTransport &)            = delete;
    LinkByteTransport &operator=(const LinkByteTransport &) = delete;
    LinkByteTransport(LinkByteTransport &&)                 = delete;
    LinkByteTransport &operator=(LinkByteTransport &&)      = delete;

    /** @brief Sends @p data and waits briefly for it to reach the OS. */
    void write(std::span<const uint8_t> data) override;

    /** @brief Takes buffered bytes, waiting up to @p timeout for the first. */
    size_t
    read(std::span<uint8_t> buffer, std::chrono::milliseconds timeout) override;

    /** @brief Sleeps on this thread. */
    void sleep(std::chrono::milliseconds duration) override;

  private:
    struct State;
    std::shared_ptr<embr::link::ITransport> m_pLink;
    std::shared_ptr<State>                  m_pState;
};

} // namespace embr::boot
