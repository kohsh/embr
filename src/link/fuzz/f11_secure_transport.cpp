/**
 * @file f11_secure_transport.cpp
 * @brief F-11 fuzzer: SecureHostTransport and SecureClientTransport over
 *        InMemoryTransport.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/channel/channel.h>
#include <embr/link/pairing/HostKey.h>
#include <embr/link/secure/SecureClientTransport.h>
#include <embr/link/secure/SecureHostTransport.h>
#include <embr/link/transport/ITransport.h>
#include <embr/link/transport/InMemoryTransport.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace
{

using embr::link::HostKey;
using embr::link::InMemoryTransport;
using embr::link::ITransport;
using embr::link::SecureClientTransport;
using embr::link::SecureHostTransport;
using embr::link::TransportCallbacks;

const embrLinkChannelIdentity_t kIdentity = {
    .magic  = {0x00U, 0x00U, 'F', 'U', 'Z', 'Z', '1', '1'},
    .pLabel = "Embr fuzz secure transport v1",
};

/** @brief Intercepts wire traffic on an InMemoryTransport for assertions. */
class SpyTransport final : public ITransport
{
  public:
    explicit SpyTransport(
        std::shared_ptr<InMemoryTransport> pInner
    )
    : m_pInner(std::move(pInner))
    {
    }

    void setCallbacks(
        TransportCallbacks callbacks
    ) override
    {
        m_callbacks = std::move(callbacks);
        m_pInner->setCallbacks(
            TransportCallbacks{
                .onConnected =
                    [this]
                {
                    if (m_callbacks.onConnected)
                    {
                        m_callbacks.onConnected();
                    }
                },
                .onDisconnected =
                    [this](const std::string &reason)
                {
                    if (m_callbacks.onDisconnected)
                    {
                        m_callbacks.onDisconnected(reason);
                    }
                },
                .onBytesReceived =
                    [this](std::span<const uint8_t> data)
                {
                    if (m_bRecordWire)
                    {
                        m_wireRx.insert(
                            m_wireRx.end(), data.begin(), data.end()
                        );
                    }
                    if (m_callbacks.onBytesReceived)
                    {
                        m_callbacks.onBytesReceived(data);
                    }
                },
            }
        );
    }

    bool start() override
    {
        return m_pInner->start();
    }

    void stop() override
    {
        m_pInner->stop();
    }

    bool send(
        std::span<const uint8_t> data
    ) override
    {
        if (m_bRecordWire)
        {
            m_wireTx.insert(m_wireTx.end(), data.begin(), data.end());
        }
        return m_pInner->send(data);
    }

    void flush(
        std::chrono::milliseconds timeout
    ) override
    {
        m_pInner->flush(timeout);
    }

    [[nodiscard]] bool isConnected() const override
    {
        return m_pInner->isConnected();
    }

    [[nodiscard]] std::string endpointDescription() const override
    {
        return m_pInner->endpointDescription();
    }

    [[nodiscard]] bool isLoopbackPeer() const override
    {
        return m_pInner->isLoopbackPeer();
    }

    void setRecordWire(
        bool bRecord
    )
    {
        m_bRecordWire = bRecord;
    }

    void clearWire()
    {
        m_wireTx.clear();
        m_wireRx.clear();
    }

    [[nodiscard]] const std::vector<uint8_t> &wireTx() const
    {
        return m_wireTx;
    }

    [[nodiscard]] const std::vector<uint8_t> &wireRx() const
    {
        return m_wireRx;
    }

    [[nodiscard]] InMemoryTransport &inner() const
    {
        return *m_pInner;
    }

  private:
    std::shared_ptr<InMemoryTransport> m_pInner;
    TransportCallbacks                 m_callbacks;
    bool                               m_bRecordWire = false;
    std::vector<uint8_t>               m_wireTx;
    std::vector<uint8_t>               m_wireRx;
};

struct EndpointTracker
{
    std::atomic<bool>    stopped{false};
    bool                 connected = false;
    std::vector<uint8_t> received;

    TransportCallbacks makeCallbacks()
    {
        return TransportCallbacks{
            .onConnected =
                [this]
            {
                if (stopped.load())
                {
                    std::abort();
                }
                connected = true;
            },
            .onDisconnected =
                [this](const std::string & /*reason*/)
            {
                if (stopped.load())
                {
                    std::abort();
                }
                connected = false;
            },
            .onBytesReceived =
                [this](std::span<const uint8_t> data)
            {
                if (stopped.load())
                {
                    std::abort();
                }
                received.insert(received.end(), data.begin(), data.end());
            },
        };
    }
};

std::vector<uint8_t>
makeDistinctPayload
(
    size_t  len,
    uint8_t tag
)
{
    std::vector<uint8_t> out(len);
    for (size_t i = 0U; i < len; ++i)
    {
        const size_t val =
            ((static_cast<size_t>(tag) * 37U) + (i * 13U)) ^ 0x5AU;
        out[i] = static_cast<uint8_t>(val);
    }
    return out;
}

struct FuzzSession
{
    std::shared_ptr<InMemoryTransport>   pHostMem;
    std::shared_ptr<InMemoryTransport>   pClientMem;
    std::shared_ptr<SpyTransport>        pHostSpy;
    std::shared_ptr<SpyTransport>        pClientSpy;
    std::shared_ptr<SecureHostTransport> pHost;
    std::shared_ptr<ITransport>          pClient;
    EndpointTracker                      hostTracker;
    EndpointTracker                      clientTracker;
    std::vector<uint8_t>                 expectedToHost;
    std::vector<uint8_t>                 expectedToClient;
    bool                                 bClientSecure = false;
    bool                                 bTampered     = false;
    bool                                 bCleanOrder   = true;
    uint8_t                              tag           = 1U;
};

void
sendChecked
(
    ITransport                 &sender,
    SpyTransport               &spy,
    const SecureHostTransport  &host,
    const ITransport           &client,
    std::vector<uint8_t>       &expectedOut,
    bool                        bCleanOrder,
    bool                        bTampered,
    bool                        bEncrypts,
    const std::vector<uint8_t> &msg
)
{
    const bool bWasEnc =
        bEncrypts && host.isEncrypted() && client.isConnected();
    if (bWasEnc)
    {
        spy.clearWire();
        spy.setRecordWire(true);
    }
    const bool bSent = sender.send(msg);
    spy.setRecordWire(false);
    if (bSent && bCleanOrder && !bTampered)
    {
        expectedOut.insert(expectedOut.end(), msg.begin(), msg.end());
    }
    if (bWasEnc && bSent && (msg.size() >= 16U) &&
        !std::ranges::search(spy.wireTx(), msg).empty())
    {
        std::abort();
    }
}

void
runTransportOp
(
    FuzzSession        &s,
    FuzzedDataProvider &fdp
)
{
    const auto op = fdp.ConsumeIntegralInRange<uint8_t>(0U, 8U);
    switch (op)
    {
        case 0U:
            if (!s.hostTracker.stopped.load())
            {
                (void)s.pHost->start();
            }
            break;
        case 1U:
            if (!s.clientTracker.stopped.load())
            {
                (void)s.pClient->start();
            }
            break;
        case 2U:
        {
            const auto len = fdp.ConsumeIntegralInRange<size_t>(1U, 64U);
            const auto msg = makeDistinctPayload(len, s.tag++);
            sendChecked(
                *s.pClient, *s.pClientSpy, *s.pHost, *s.pClient,
                s.expectedToHost, s.bCleanOrder, s.bTampered, s.bClientSecure,
                msg
            );
            break;
        }
        case 3U:
        {
            const auto len = fdp.ConsumeIntegralInRange<size_t>(1U, 64U);
            const auto msg = makeDistinctPayload(len, s.tag++);
            sendChecked(
                *s.pHost, *s.pHostSpy, *s.pHost, *s.pClient, s.expectedToClient,
                s.bCleanOrder, s.bTampered, true, msg
            );
            break;
        }
        case 4U:
            if (!s.hostTracker.stopped.load() &&
                !s.clientTracker.stopped.load())
            {
                const auto len = fdp.ConsumeIntegralInRange<size_t>(1U, 48U);
                const auto raw = fdp.ConsumeBytes<uint8_t>(len);
                s.bTampered    = true;
                s.bCleanOrder  = false;
                if (fdp.ConsumeBool())
                {
                    s.pHostMem->injectIncomingBytes(raw);
                }
                else
                {
                    s.pClientMem->injectIncomingBytes(raw);
                }
            }
            break;
        case 5U:
            s.pHostMem->disconnect("fuzz disconnect");
            s.bCleanOrder = false;
            break;
        case 6U:
            s.pClient->stop();
            s.clientTracker.stopped.store(true);
            s.bCleanOrder = false;
            break;
        case 7U:
            s.pHost->stop();
            s.hostTracker.stopped.store(true);
            s.bCleanOrder = false;
            break;
        case 8U:
            s.pHost->flush(std::chrono::milliseconds(1));
            s.pClient->flush(std::chrono::milliseconds(1));
            break;
        default: break;
    }
}

/** @brief A client's hello that arrives in two parts, with the host sending
 *         before, between and after them: nothing it accepts may be lost. */
void
checkSendsDuringHandshake
(
    FuzzedDataProvider &fdp
)
{
    HostKey::Bytes secret{};
    secret.fill(0x21U);
    static const auto kKey      = HostKey::fromSecret(secret);
    auto [pHostMem, pClientMem] = InMemoryTransport::createPair();
    auto pHost                  = std::make_shared<SecureHostTransport>(
        kIdentity, pHostMem, kKey, fdp.ConsumeBool()
    );
    std::vector<uint8_t> wire;
    pHost->setCallbacks({});
    pClientMem->setCallbacks(
        TransportCallbacks{
            .onConnected     = {},
            .onDisconnected  = {},
            .onBytesReceived = [&wire](std::span<const uint8_t> data)
            { wire.insert(wire.end(), data.begin(), data.end()); },
        }
    );
    if (!pHost->start() || !pClientMem->start() || !pHost->isConnected())
    {
        std::abort();
    }

    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> random{};
    random.fill(0x33U);
    embrLinkChannel_t client{};
    embrLinkChannelInitClient(&client, &kIdentity, random.data());
    std::array<uint8_t, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE> hello{};
    embrLinkChannelClientHello(&client, hello.data());

    std::vector<uint8_t> expected;
    uint8_t              tag       = 1U;
    const auto           hostSends = [&]
    {
        const auto count = fdp.ConsumeIntegralInRange<size_t>(0U, 2U);
        for (size_t i = 0U; i < count; ++i)
        {
            const auto msg = makeDistinctPayload(
                fdp.ConsumeIntegralInRange<size_t>(1U, 64U), tag++
            );
            if (!pHost->send(msg))
            {
                std::abort();
            }
            expected.insert(expected.end(), msg.begin(), msg.end());
        }
    };
    const auto cut = fdp.ConsumeIntegralInRange<size_t>(0U, hello.size());
    const std::span<const uint8_t> bytes(hello);
    hostSends();
    (void)pClientMem->send(bytes.first(cut));
    hostSends();
    (void)pClientMem->send(bytes.subspan(cut));
    hostSends();

    std::vector<uint8_t> received;
    const auto           state = embrLinkChannelFeed(
        &client, wire.data(), wire.size(),
        [](const uint8_t *pBytes, size_t len, void *pUserData)
        {
            auto *pOut = static_cast<std::vector<uint8_t> *>(pUserData);
            pOut->insert(pOut->end(), pBytes, pBytes + len);
        },
        nullptr, &received
    );
    if ((state != EMBR_LINK_CHANNEL_ESTABLISHED) || (received != expected))
    {
        std::abort();
    }
    pClientMem->stop();
    pHost->stop();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    if (fdp.ConsumeIntegralInRange<uint8_t>(0U, 7U) == 7U)
    {
        checkSendsDuringHandshake(fdp);
        return 0;
    }

    HostKey::Bytes secret{};
    const auto     secretBytes = fdp.ConsumeBytes<uint8_t>(secret.size());
    secret.fill(0x21U);
    if (!secretBytes.empty())
    {
        std::memcpy(secret.data(), secretBytes.data(), secretBytes.size());
    }
    secret[0]       |= 1U;
    const auto pKey  = HostKey::fromSecret(secret);

    const bool  bRequireSecure = fdp.ConsumeBool();
    const bool  bClientSecure  = fdp.ConsumeBool();
    const auto  pinMode        = fdp.ConsumeIntegralInRange<uint8_t>(0U, 2U);
    std::string pin;
    if (pinMode == 1U)
    {
        pin = pKey->fingerprint();
    }
    else if (pinMode == 2U)
    {
        pin        = pKey->fingerprint();
        pin.back() = (pin.back() == '0') ? '1' : '0';
    }

    FuzzSession s;
    s.bClientSecure                    = bClientSecure;
    std::tie(s.pHostMem, s.pClientMem) = InMemoryTransport::createPair();
    s.pHostSpy   = std::make_shared<SpyTransport>(s.pHostMem);
    s.pClientSpy = std::make_shared<SpyTransport>(s.pClientMem);
    s.pHost      = std::make_shared<SecureHostTransport>(
        kIdentity, s.pHostSpy, pKey, bRequireSecure
    );
    s.pClient = bClientSecure
                    ? std::static_pointer_cast<ITransport>(
                          std::make_shared<SecureClientTransport>(
                              kIdentity, s.pClientSpy, pin
                          )
                      )
                    : std::static_pointer_cast<ITransport>(s.pClientSpy);

    s.pHost->setCallbacks(s.hostTracker.makeCallbacks());
    s.pClient->setCallbacks(s.clientTracker.makeCallbacks());

    const auto hostChunk   = fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
    const auto clientChunk = fdp.ConsumeIntegralInRange<size_t>(0U, 64U);
    s.pHostMem->setMaxReceiveChunkSize(hostChunk);
    s.pClientMem->setMaxReceiveChunkSize(clientChunk);

    const auto ops = fdp.ConsumeIntegralInRange<size_t>(1U, 30U);
    for (size_t i = 0U; (i < ops) && (fdp.remaining_bytes() > 0U); ++i)
    {
        runTransportOp(s, fdp);
    }

    const size_t sniffPrefix =
        std::min(s.expectedToHost.size(), size_t{EMBR_LINK_CHANNEL_MAGIC_SIZE});
    const bool bPlainEstablished =
        !bClientSecure && !s.expectedToHost.empty() &&
        !std::equal(
            s.expectedToHost.begin(),
            s.expectedToHost.begin() + static_cast<std::ptrdiff_t>(sniffPrefix),
            std::begin(kIdentity.magic)
        );

    if (s.bCleanOrder && !s.bTampered && (pinMode != 2U) &&
        (!bRequireSecure || bClientSecure) && s.pHost->isConnected() &&
        s.pClient->isConnected() &&
        (s.pHost->isEncrypted() || bPlainEstablished) &&
        ((s.hostTracker.received != s.expectedToHost) ||
         (s.clientTracker.received != s.expectedToClient)))
    {
        std::abort();
    }

    s.pClient->stop();
    s.clientTracker.stopped.store(true);
    s.pHost->stop();
    s.hostTracker.stopped.store(true);

    return 0;
}
