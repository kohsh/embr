/**
 * @file SecureClientTransport.cpp
 * @ingroup embr_link_secure
 * @brief A client's end of the secure channel.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/Hex.h>
#include <embr/link/secure/SecureClientTransport.h>

/* ==== Application Includes ================================================ */
#include "OrderedSender.h"
#include "SecureLink.h"

/* ==== Standard Library Includes =========================================== */
#include <mutex>
#include <utility>
#include <vector>

namespace embr::link
{

/* ==== Internal Types ====================================================== */

struct SecureClientTransport::Impl
{
    std::shared_ptr<embr::link::ITransport> pInner;
    std::string                             pinned;
    embr::link::TransportCallbacks          callbacks;
    OrderedSender                           out;

    mutable std::mutex mutex; /**< Guards the members below. */
    SecureLink         link;
    bool               bUp     = false; /**< Reported connected. */
    bool               bFailed = false; /**< Takes no more bytes. */
    bool        bReported = false; /**< This connection's end was reported. */
    std::string fingerprint;

    Impl(
        const embrLinkChannelIdentity_t        &identity,
        std::shared_ptr<embr::link::ITransport> inner,
        std::string                             pin
    )
    : pInner(std::move(inner)), pinned(std::move(pin)), out(pInner),
      link(
          identity,
          [this](std::span<const uint8_t> data)
          {
              out.queue(data);
              return true;
          }
      )
    {
        for (char &c : pinned)
        {
            if ((c >= 'A') && (c <= 'F'))
            {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
    }

    void onConnected()
    {
        bool bFail = false;
        {
            const std::scoped_lock lock(mutex);
            bUp = false;
            fingerprint.clear();
            out.clear();
            bFail     = !link.startClient();
            bFailed   = bFail;
            bReported = bFail;
        }
        (void)out.drain();
        if (bFail && callbacks.onDisconnected)
        {
            callbacks.onDisconnected("the random generator failed");
        }
    }

    void onBytes(
        std::span<const uint8_t> data
    )
    {
        std::vector<uint8_t> plain;
        std::string          failure;
        bool                 bNowUp = false;
        {
            const std::scoped_lock lock(mutex);
            if (bFailed)
            {
                return;
            }
            const bool bWasUp = (link.state() == EMBR_LINK_CHANNEL_ESTABLISHED);
            if (link.feed(data, plain) == EMBR_LINK_CHANNEL_FAILED)
            {
                failure = "the encrypted channel failed";
            }
            else if (!bWasUp && (link.state() == EMBR_LINK_CHANNEL_ESTABLISHED))
            {
                fingerprint = embr::link::Hex::encode(link.hostFingerprint());
                if (!pinned.empty() && (fingerprint != pinned))
                {
                    failure = "the host's key " + fingerprint +
                              " is not the expected " + pinned;
                }
                else
                {
                    bUp    = true;
                    bNowUp = true;
                }
            }
            if (!failure.empty())
            {
                bFailed   = true;
                bReported = true;
                bUp       = false;
                plain.clear(); // Nothing from a wrong host.
                out.clear();
            }
        }
        (void)out.drain();
        if (bNowUp && callbacks.onConnected)
        {
            callbacks.onConnected();
        }
        if (!plain.empty() && callbacks.onBytesReceived)
        {
            callbacks.onBytesReceived(plain);
        }
        if (!failure.empty() && callbacks.onDisconnected)
        {
            callbacks.onDisconnected(failure);
        }
    }

    void onDisconnected(
        const std::string &reason
    )
    {
        bool bReport = false;
        {
            const std::scoped_lock lock(mutex);
            bReport   = !bReported;
            bReported = false; // The next attempt may be refused, too.
            bUp       = false;
            bFailed   = true;
        }
        if (bReport && callbacks.onDisconnected)
        {
            callbacks.onDisconnected(reason);
        }
    }
};

/* ==== Public Function Implementations ===================================== */

SecureClientTransport::SecureClientTransport
(
    const embrLinkChannelIdentity_t        &identity,
    std::shared_ptr<embr::link::ITransport> pInner,
    std::string                             pinnedFingerprint
)
: m_pImpl(
      std::make_shared<Impl>(
          identity,
          std::move(pInner),
          std::move(pinnedFingerprint)
      )
  )
{
}

SecureClientTransport::~SecureClientTransport()
{
    m_pImpl->pInner->stop();
}

void
SecureClientTransport::setCallbacks
(
    embr::link::TransportCallbacks callbacks
)
{
    m_pImpl->callbacks             = std::move(callbacks);
    const std::weak_ptr<Impl> weak = m_pImpl;
    m_pImpl->pInner->setCallbacks(
        embr::link::TransportCallbacks{
            .onConnected =
                [weak]
            {
                if (const auto pImpl = weak.lock())
                {
                    pImpl->onConnected();
                }
            },
            .onDisconnected =
                [weak](const std::string &reason)
            {
                if (const auto pImpl = weak.lock())
                {
                    pImpl->onDisconnected(reason);
                }
            },
            .onBytesReceived =
                [weak](std::span<const uint8_t> data)
            {
                if (const auto pImpl = weak.lock())
                {
                    pImpl->onBytes(data);
                }
            },
        }
    );
}

bool
SecureClientTransport::start()
{
    return m_pImpl->pInner->start();
}

void
SecureClientTransport::stop()
{
    m_pImpl->pInner->stop();
}

bool
SecureClientTransport::send
(
    std::span<const uint8_t> data
)
{
    // What was refused before goes first. Until it has gone, take no more.
    if (!m_pImpl->out.drain())
    {
        return false;
    }
    {
        const std::scoped_lock lock(m_pImpl->mutex);
        if (!m_pImpl->bUp || !m_pImpl->link.seal(data))
        {
            return false;
        }
    }
    (void)m_pImpl->out.drain(); // A refused record is kept, so it counts.
    return true;
}

void
SecureClientTransport::flush
(
    std::chrono::milliseconds timeout
)
{
    (void)m_pImpl->out.drain();
    m_pImpl->pInner->flush(timeout);
}

bool
SecureClientTransport::isConnected() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->bUp;
}

std::string
SecureClientTransport::endpointDescription() const
{
    const std::string fingerprint = hostFingerprint();
    std::string       out         = m_pImpl->pInner->endpointDescription();
    if (!fingerprint.empty())
    {
        out += " (encrypted, host key " + fingerprint + ")";
    }
    return out;
}

bool
SecureClientTransport::isLoopbackPeer() const
{
    return m_pImpl->pInner->isLoopbackPeer();
}

std::string
SecureClientTransport::hostFingerprint() const
{
    const std::scoped_lock lock(m_pImpl->mutex);
    return m_pImpl->fingerprint;
}

} // namespace embr::link
