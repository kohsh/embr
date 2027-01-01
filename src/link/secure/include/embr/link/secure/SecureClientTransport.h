/**
 * @file SecureClientTransport.h
 * @ingroup embr_link_secure
 * @brief A client's end of the secure channel, around a connection to a host.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/link/channel/channel.h>
#include <embr/link/transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <string>

namespace embr::link
{

/**
 * @brief Encrypts a client's link to a host (`SecureHostTransport` on the
 *        other end), so the client above sends and sees plain wire frames.
 *
 * On each connection it sends its hello and reports itself connected only
 * once the host has answered, and (if pinned) proved it holds the expected
 * key; a wrong key is reported as a disconnect and nothing is sent.
 * So is a connection that is refused, or ends before that.
 * @since link_secure 1.0.0
 */
class SecureClientTransport final : public embr::link::ITransport
{
  public:
    /**
     * @param identity The product's channel protocol (static storage).
     * @param pInner The connection to the host.
     * @param pinnedFingerprint The host key's fingerprint in hex, as the
     *        host shows it; empty: any host (the fingerprint is then
     *        available to show once connected).
     */
    SecureClientTransport(
        const embrLinkChannelIdentity_t        &identity,
        std::shared_ptr<embr::link::ITransport> pInner,
        std::string                             pinnedFingerprint
    );
    ~SecureClientTransport() override;
    SecureClientTransport(const SecureClientTransport &)            = delete;
    SecureClientTransport &operator=(const SecureClientTransport &) = delete;

    void setCallbacks(embr::link::TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    void flush(std::chrono::milliseconds timeout) override;
    [[nodiscard]] bool isConnected() const override;
    /** @brief The connection's, with the host key's fingerprint once up. */
    [[nodiscard]] std::string endpointDescription() const override;
    [[nodiscard]] bool        isLoopbackPeer() const override;

    /** @brief The connected host key's fingerprint in hex; empty before. */
    [[nodiscard]] std::string hostFingerprint() const;

  private:
    struct Impl;
    std::shared_ptr<Impl> m_pImpl;
};

} // namespace embr::link
