/**
 * @file SecureHostTransport.h
 * @brief The host's end of the secure channel, around a network transport.
 *
 * @defgroup embr_link_secure Link Secure (C++20)
 * @brief The secure channel's transports, around any
 * `embr::link::ITransport`: a host's end (which also lets plain clients
 * through, unless told to refuse them) and a client's (which pins the host
 * key's fingerprint).
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/link/channel/channel.h>
#include <embr/link/pairing/HostKey.h>
#include <embr/link/transport/ITransport.h>

/* ==== Standard Library Includes =========================================== */
#include <memory>
#include <string>

namespace embr::link
{

/**
 * @brief Decrypts what a network client sends and encrypts what goes back,
 *        so the session above sees plain wire frames.
 *
 * The client's first bytes decide: the identity's magic starts the secure
 * channel with the host key; anything else is a plain client, let through
 * unless encryption is required (then the link reports itself down).
 * What the session sends before that is held, then sealed or passed on.
 * Thread-safe like any transport.
 * @since link_secure 1.0.0
 */
class SecureHostTransport final : public embr::link::ITransport
{
  public:
    /**
     * @param identity The product's channel protocol (static storage).
     * @param pInner The connection (TCP or WebSocket).
     * @param pKey The host's long-term key.
     * @param bRequireSecure Refuse clients that do not encrypt.
     */
    SecureHostTransport(
        const embrLinkChannelIdentity_t           &identity,
        std::shared_ptr<embr::link::ITransport>    pInner,
        std::shared_ptr<const embr::link::HostKey> pKey,
        bool                                       bRequireSecure
    );
    ~SecureHostTransport() override;
    SecureHostTransport(const SecureHostTransport &)            = delete;
    SecureHostTransport &operator=(const SecureHostTransport &) = delete;

    void setCallbacks(embr::link::TransportCallbacks callbacks) override;
    bool start() override;
    void stop() override;
    bool send(std::span<const uint8_t> data) override;
    void flush(std::chrono::milliseconds timeout) override;
    [[nodiscard]] bool        isConnected() const override;
    [[nodiscard]] std::string endpointDescription() const override;
    [[nodiscard]] bool        isLoopbackPeer() const override;

    /** @brief True once the client's channel is established. */
    [[nodiscard]] bool isEncrypted() const;

  private:
    struct Impl;
    std::shared_ptr<Impl> m_pImpl;
};

} // namespace embr::link

/** @} */ /* end of embr_link_secure */
