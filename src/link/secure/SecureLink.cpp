/**
 * @file SecureLink.cpp
 * @ingroup embr_link_secure
 * @brief One end of the secure channel, over a byte sender.
 */

/* ==== Application Includes ================================================ */
#include "SecureLink.h"

/* ==== Library Includes ==================================================== */
#include <embr/link/pairing/SecureRandom.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <utility>

namespace embr::link
{

namespace
{

struct FeedContext
{
    std::vector<uint8_t>     *pPlain;
    const SecureLink::Sender *pSend;
};

void
onPlain
(
    const uint8_t *pData,
    size_t         len,
    void *pUserData // NOLINT(misc-const-correctness): embrLinkChannelSink_t
)
{
    const auto *pContext = static_cast<const FeedContext *>(pUserData);
    pContext->pPlain->insert(pContext->pPlain->end(), pData, pData + len);
}

void
onWire
(
    const uint8_t *pData,
    size_t         len,
    void *pUserData // NOLINT(misc-const-correctness): embrLinkChannelSink_t
)
{
    const auto *pContext = static_cast<const FeedContext *>(pUserData);
    (void)(*pContext->pSend)(std::span<const uint8_t>(pData, len));
}

} // namespace

/* ==== Public Function Implementations ===================================== */

SecureLink::SecureLink
(
    const embrLinkChannelIdentity_t &identity,
    Sender                           sender
)
: m_pIdentity(&identity), m_send(std::move(sender))
{
    m_channel.state = static_cast<uint8_t>(EMBR_LINK_CHANNEL_FAILED);
}

SecureLink::~SecureLink()
{
    embrLinkChannelWipe(&m_channel);
}

bool
SecureLink::startClient()
{
    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> random{};
    if (!embr::link::SecureRandom::fill(random))
    {
        return false;
    }
    embrLinkChannelInitClient(&m_channel, m_pIdentity, random.data());
    std::ranges::fill(random, uint8_t{0});
    std::array<uint8_t, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE> hello{};
    embrLinkChannelClientHello(&m_channel, hello.data());
    return m_send(hello);
}

bool
SecureLink::startHost
(
    std::span<const uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> secret
)
{
    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> random{};
    if (!embr::link::SecureRandom::fill(random))
    {
        return false;
    }
    embrLinkChannelInitHost(
        &m_channel, m_pIdentity, secret.data(), random.data()
    );
    std::ranges::fill(random, uint8_t{0});
    return true;
}

embrLinkChannelState_t
SecureLink::feed
(
    std::span<const uint8_t> data,
    std::vector<uint8_t>    &plain
)
{
    FeedContext context{.pPlain = &plain, .pSend = &m_send};
    return embrLinkChannelFeed(
        &m_channel, data.data(), data.size(), onPlain, onWire, &context
    );
}

bool
SecureLink::seal
(
    std::span<const uint8_t> plain
)
{
    std::array<uint8_t, EMBR_LINK_CHANNEL_MAX_RECORD> record{};
    while (!plain.empty())
    {
        const size_t take =
            std::min<size_t>(plain.size(), EMBR_LINK_CHANNEL_MAX_PLAIN);
        const size_t size = embrLinkChannelSeal(
            &m_channel, plain.data(), take, record.data(), record.size()
        );
        if ((size == 0U) ||
            !m_send(std::span<const uint8_t>(record.data(), size)))
        {
            return false;
        }
        plain = plain.subspan(take);
    }
    return true;
}

embrLinkChannelState_t
SecureLink::state() const
{
    return embrLinkChannelGetState(&m_channel);
}

SecureLink::Fingerprint
SecureLink::hostFingerprint() const
{
    Fingerprint out{};
    embrLinkChannelFingerprint(embrLinkChannelHostKey(&m_channel), out.data());
    return out;
}

} // namespace embr::link
