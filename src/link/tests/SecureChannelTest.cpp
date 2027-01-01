/**
 * @file SecureChannelTest.cpp
 * @brief Unit tests for the secure channel: the C channel, the host key and
 *        the secure transports around an in-memory link.
 */

/* ==== Library Includes ==================================================== */
#include "EndpointRecorder.h"

#include <embr/link/channel/channel.h>
#include <embr/link/pairing/HostKey.h>
#include <embr/link/secure/SecureClientTransport.h>
#include <embr/link/secure/SecureHostTransport.h>
#include <embr/link/transport/InMemoryTransport.h>
#include <gtest/gtest.h>

/* ==== Standard Library Includes =========================================== */
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using embr::link::HostKey;
using embr::link::InMemoryTransport;
using embr::link::SecureClientTransport;
using embr::link::SecureHostTransport;
using embr::link::testing::EndpointRecorder;

using Bytes = std::vector<uint8_t>;

/** @brief A product's channel protocol, for the tests. */
const embrLinkChannelIdentity_t kIdentity = {
    .magic  = {0x00U, 0x00U, 'T', 'E', 'S', 'T', '0', '1'},
    .pLabel = "Embr test channel v1",
};

/** @brief The host key file's tag, for the tests. */
constexpr std::string_view kKeyTag = "embr-test-host-key";

/* ==== Static Function Implementations ===================================== */

/** @brief 32 bytes of @p fill: a key or random input for tests. */
std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE>
filled
(
    uint8_t fill
)
{
    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> out{};
    out.fill(fill);
    return out;
}

void
append
(
    const uint8_t *pData,
    size_t         len,
    void          *pUserData
)
{
    auto *pOut = static_cast<Bytes *>(pUserData);
    pOut->insert(pOut->end(), pData, pData + len);
}

/** @brief Both ends of a channel in memory, the handshake done. */
struct ChannelPair
{
    embrLinkChannel_t client{};
    embrLinkChannel_t host{};

    ChannelPair()
    {
        const auto hostSecret   = filled(0x11U);
        const auto hostRandom   = filled(0x22U);
        const auto clientRandom = filled(0x33U);
        embrLinkChannelInitHost(
            &host, &kIdentity, hostSecret.data(), hostRandom.data()
        );
        embrLinkChannelInitClient(&client, &kIdentity, clientRandom.data());

        std::array<uint8_t, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE> hello{};
        embrLinkChannelClientHello(&client, hello.data());
        Bytes reply;
        EXPECT_EQ(
            embrLinkChannelFeed(
                &host, hello.data(), hello.size(), nullptr, append, &reply
            ),
            EMBR_LINK_CHANNEL_ESTABLISHED
        );
        EXPECT_EQ(reply.size(), EMBR_LINK_CHANNEL_HOST_HELLO_SIZE);
        EXPECT_EQ(
            embrLinkChannelFeed(
                &client, reply.data(), reply.size(), nullptr, nullptr, nullptr
            ),
            EMBR_LINK_CHANNEL_ESTABLISHED
        );
    }

    /** @brief Seals @p plain from @p from. */
    static Bytes seal(
        embrLinkChannel_t &from,
        const Bytes       &plain
    )
    {
        Bytes record(plain.size() + EMBR_LINK_CHANNEL_RECORD_OVERHEAD);
        record.resize(embrLinkChannelSeal(
            &from, plain.data(), plain.size(), record.data(), record.size()
        ));
        return record;
    }

    /** @brief Feeds @p wire to @p to, @p chunk bytes at a time. */
    static Bytes open(
        embrLinkChannel_t      &to,
        const Bytes            &wire,
        embrLinkChannelState_t &state,
        size_t                  chunk = 4096U
    )
    {
        Bytes plain;
        for (size_t at = 0U; at < wire.size(); at += chunk)
        {
            state = embrLinkChannelFeed(
                &to, &wire[at], std::min(chunk, wire.size() - at), append,
                nullptr, &plain
            );
        }
        return plain;
    }
};

/** @brief A host and a client, each wrapped, on an in-memory link. */
struct SecurePair
{
    std::shared_ptr<InMemoryTransport>      pHostInner;
    std::shared_ptr<InMemoryTransport>      pClientInner;
    std::shared_ptr<SecureHostTransport>    pHost;
    std::shared_ptr<embr::link::ITransport> pClient;
    EndpointRecorder                        hostRec;
    EndpointRecorder                        clientRec;

    SecurePair(
        const std::shared_ptr<const HostKey> &pKey,
        bool                                  bRequireSecure,
        bool                                  bClientSecure,
        const std::string                    &pin = {}
    )
    {
        std::tie(pHostInner, pClientInner) = InMemoryTransport::createPair();
        pHost = std::make_shared<SecureHostTransport>(
            kIdentity, pHostInner, pKey, bRequireSecure
        );
        if (bClientSecure)
        {
            pClient = std::make_shared<SecureClientTransport>(
                kIdentity, pClientInner, pin
            );
        }
        else
        {
            pClient = pClientInner;
        }
        pHost->setCallbacks(hostRec.makeCallbacks());
        pClient->setCallbacks(clientRec.makeCallbacks());
    }

    /** @brief Starts both ends: the in-memory link connects (and the
     *         handshake runs) at once. */
    void start() const
    {
        EXPECT_TRUE(pHost->start());
        EXPECT_TRUE(pClient->start());
    }

    ~SecurePair()
    {
        pClient->stop();
        pHost->stop();
    }
    SecurePair(const SecurePair &)            = delete;
    SecurePair &operator=(const SecurePair &) = delete;
};

/* ==== Tests =============================================================== */

TEST(
    SecureChannelTest,
    RecordsRoundTripBothWaysInAnyChunks
)
{
    ChannelPair            pair;
    embrLinkChannelState_t state = EMBR_LINK_CHANNEL_FAILED;

    const Bytes toHost = {0x01U, 0x02U, 0x00U, 0x03U};
    Bytes       wire   = ChannelPair::seal(pair.client, toHost);
    const Bytes more   = ChannelPair::seal(pair.client, {0xAAU});
    wire.insert(wire.end(), more.begin(), more.end());
    EXPECT_EQ(
        ChannelPair::open(pair.host, wire, state, 1U),
        (Bytes{0x01U, 0x02U, 0x00U, 0x03U, 0xAAU})
    );
    EXPECT_EQ(state, EMBR_LINK_CHANNEL_ESTABLISHED);

    const Bytes big(EMBR_LINK_CHANNEL_MAX_PLAIN, 0x5AU);
    EXPECT_EQ(
        ChannelPair::open(
            pair.client, ChannelPair::seal(pair.host, big), state
        ),
        big
    );
    EXPECT_EQ(state, EMBR_LINK_CHANNEL_ESTABLISHED);
    // Encrypted: the plaintext does not appear on the wire.
    const Bytes sealed = ChannelPair::seal(pair.host, Bytes(16U, 0x00U));
    EXPECT_NE(
        Bytes(sealed.begin() + EMBR_LINK_CHANNEL_RECORD_OVERHEAD, sealed.end()),
        Bytes(16U, 0x00U)
    );
}

TEST(
    SecureChannelTest,
    BothEndsAgreeOnTheHostKey
)
{
    const ChannelPair pair;
    const auto        pKey = HostKey::fromSecret(filled(0x11U));
    EXPECT_EQ(
        Bytes(
            embrLinkChannelHostKey(&pair.client),
            embrLinkChannelHostKey(&pair.client) + EMBR_LINK_CHANNEL_KEY_SIZE
        ),
        Bytes(pKey->publicKey().begin(), pKey->publicKey().end())
    );
    EXPECT_EQ(
        pKey->fingerprint().size(), 2U * EMBR_LINK_CHANNEL_FINGERPRINT_SIZE
    );
}

TEST(
    SecureChannelTest,
    AlteredReplayedOrReorderedRecordsFail
)
{
    embrLinkChannelState_t state = EMBR_LINK_CHANNEL_ESTABLISHED;
    {
        ChannelPair pair;
        Bytes       record  = ChannelPair::seal(pair.client, {1U, 2U, 3U});
        record.back()      ^= 0x01U;
        EXPECT_TRUE(ChannelPair::open(pair.host, record, state).empty());
        EXPECT_EQ(state, EMBR_LINK_CHANNEL_FAILED);
        // Failed for good.
        EXPECT_EQ(
            embrLinkChannelSeal(
                &pair.host, record.data(), 1U, record.data(), 64U
            ),
            0U
        );
    }
    {
        ChannelPair pair;
        const Bytes record = ChannelPair::seal(pair.client, {1U});
        EXPECT_EQ(ChannelPair::open(pair.host, record, state), Bytes{1U});
        EXPECT_TRUE(ChannelPair::open(pair.host, record, state).empty());
        EXPECT_EQ(state, EMBR_LINK_CHANNEL_FAILED);
    }
    {
        ChannelPair pair;
        const Bytes first  = ChannelPair::seal(pair.client, {1U});
        const Bytes second = ChannelPair::seal(pair.client, {2U});
        EXPECT_TRUE(ChannelPair::open(pair.host, second, state).empty());
        EXPECT_EQ(state, EMBR_LINK_CHANNEL_FAILED);
    }
    {
        ChannelPair pair;
        Bytes       tooLong = {0xFFU, 0xFFU};
        tooLong.resize(64U, 0U);
        (void)ChannelPair::open(pair.host, tooLong, state);
        EXPECT_EQ(state, EMBR_LINK_CHANNEL_FAILED);
    }
}

TEST(
    SecureChannelTest,
    ABadHelloOrWeakKeyFails
)
{
    const auto secret = filled(0x11U);
    const auto random = filled(0x22U);

    embrLinkChannel_t host{};
    embrLinkChannelInitHost(&host, &kIdentity, secret.data(), random.data());
    Bytes hello(EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE, 0x00U);
    hello[2] = 'X'; // not the magic
    EXPECT_EQ(
        embrLinkChannelFeed(
            &host, hello.data(), hello.size(), nullptr, nullptr, nullptr
        ),
        EMBR_LINK_CHANNEL_FAILED
    );

    // The magic with an all-zero (small-order) key: refused, no reply.
    embrLinkChannelInitHost(&host, &kIdentity, secret.data(), random.data());
    std::copy_n(kIdentity.magic, EMBR_LINK_CHANNEL_MAGIC_SIZE, hello.begin());
    Bytes reply;
    EXPECT_EQ(
        embrLinkChannelFeed(
            &host, hello.data(), hello.size(), nullptr, append, &reply
        ),
        EMBR_LINK_CHANNEL_FAILED
    );
    EXPECT_TRUE(reply.empty());
}

TEST(
    SecureChannelTest,
    AnotherProductsChannelIsRefused
)
{
    const auto secret = filled(0x11U);
    const auto random = filled(0x22U);

    // Another magic: the host refuses the hello.
    const embrLinkChannelIdentity_t otherMagic = {
        .magic  = {0x00U, 0x00U, 'O', 'T', 'H', 'E', 'R', '1'},
        .pLabel = kIdentity.pLabel,
    };
    embrLinkChannel_t client{};
    embrLinkChannel_t host{};
    embrLinkChannelInitHost(&host, &kIdentity, secret.data(), random.data());
    embrLinkChannelInitClient(&client, &otherMagic, random.data());
    std::array<uint8_t, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE> hello{};
    embrLinkChannelClientHello(&client, hello.data());
    EXPECT_EQ(
        embrLinkChannelFeed(
            &host, hello.data(), hello.size(), nullptr, nullptr, nullptr
        ),
        EMBR_LINK_CHANNEL_FAILED
    );

    // The same magic but another label: the keys differ, so the first
    // record fails to open.
    const embrLinkChannelIdentity_t otherLabel = {
        .magic  = {0x00U, 0x00U, 'T', 'E', 'S', 'T', '0', '1'},
        .pLabel = "Another product v1",
    };
    embrLinkChannelInitHost(&host, &kIdentity, secret.data(), random.data());
    embrLinkChannelInitClient(&client, &otherLabel, random.data());
    embrLinkChannelClientHello(&client, hello.data());
    Bytes reply;
    ASSERT_EQ(
        embrLinkChannelFeed(
            &host, hello.data(), hello.size(), nullptr, append, &reply
        ),
        EMBR_LINK_CHANNEL_ESTABLISHED
    );
    ASSERT_EQ(
        embrLinkChannelFeed(
            &client, reply.data(), reply.size(), nullptr, nullptr, nullptr
        ),
        EMBR_LINK_CHANNEL_ESTABLISHED
    );
    const std::array<uint8_t, 3>                      plain{1U, 2U, 3U};
    std::array<uint8_t, EMBR_LINK_CHANNEL_MAX_RECORD> record{};
    const size_t size = embrLinkChannelSeal(
        &client, plain.data(), plain.size(), record.data(), record.size()
    );
    ASSERT_GT(size, 0U);
    Bytes opened;
    EXPECT_EQ(
        embrLinkChannelFeed(
            &host, record.data(), size, append, nullptr, &opened
        ),
        EMBR_LINK_CHANNEL_FAILED
    );
    EXPECT_TRUE(opened.empty());
}

TEST(
    SecureChannelTest,
    TheHostKeyIsKeptInItsFile
)
{
    const auto file =
        std::filesystem::temp_directory_path() / "embr-host-key-test.txt";
    std::filesystem::remove(file);

    std::string error;
    const auto  pFirst = HostKey::loadOrCreate(file, kKeyTag, error);
    ASSERT_NE(pFirst, nullptr) << error;
    EXPECT_TRUE(error.empty());
    const auto pAgain = HostKey::loadOrCreate(file, kKeyTag, error);
    ASSERT_NE(pAgain, nullptr);
    EXPECT_EQ(pAgain->fingerprint(), pFirst->fingerprint());
    EXPECT_EQ(pAgain->secret(), pFirst->secret());

    // Another product's file holds no key for this one.
    EXPECT_EQ(HostKey::loadOrCreate(file, "other-host-key", error), nullptr);

    // A key for one run only differs every time.
    EXPECT_NE(
        HostKey::loadOrCreate({}, kKeyTag, error)->fingerprint(),
        HostKey::loadOrCreate({}, kKeyTag, error)->fingerprint()
    );

    // A damaged file is reported, never replaced.
    {
        std::ofstream out(file, std::ios::trunc);
        out << "not a key\n";
    }
    EXPECT_EQ(HostKey::loadOrCreate(file, kKeyTag, error), nullptr);
    EXPECT_FALSE(error.empty());
    std::ifstream in(file);
    std::string   line;
    std::getline(in, line);
    EXPECT_EQ(line, "not a key");
    in.close();
    std::filesystem::remove(file);
}

TEST(
    SecureChannelTest,
    AHostKeyThatCannotBeSavedWorksForThisRun
)
{
    const auto dir =
        std::filesystem::temp_directory_path() / "embr-host-key-dir-test";
    std::filesystem::remove_all(dir);

    // A missing folder is made.
    std::string error;
    EXPECT_NE(
        HostKey::loadOrCreate(dir / "new" / "key.txt", kKeyTag, error), nullptr
    );
    EXPECT_TRUE(error.empty()) << error;
    EXPECT_TRUE(std::filesystem::exists(dir / "new" / "key.txt"));

    // A file where the folder should be can't hold one.
    const auto blocked = dir / "new" / "key.txt" / "key.txt";
    const auto pKey    = HostKey::loadOrCreate(blocked, kKeyTag, error);
    ASSERT_NE(pKey, nullptr);
    EXPECT_EQ(pKey->fingerprint().size(), 32U);
    EXPECT_NE(error.find("not saved"), std::string::npos) << error;
    std::filesystem::remove_all(dir);
}

TEST(
    SecureTransportTest,
    ASecureClientAndHostTalkInPlainFramesAbove
)
{
    const auto pKey = HostKey::fromSecret(filled(0x44U));
    SecurePair pair(pKey, true, true, pKey->fingerprint());
    pair.pHostInner->setMaxReceiveChunkSize(3U);

    // The host's session may speak before the client's mode is known.
    const Bytes early = {0x10U, 0x20U};
    EXPECT_TRUE(pair.pHost->send(early));
    pair.start();

    ASSERT_TRUE(pair.clientRec.waitConnects(1));
    EXPECT_TRUE(pair.pClient->isConnected());
    EXPECT_TRUE(pair.pHost->isEncrypted());
    EXPECT_EQ(pair.clientRec.copyReceived(), early);

    const Bytes up = {0x01U, 0x00U, 0x02U};
    EXPECT_TRUE(pair.pClient->send(up));
    EXPECT_EQ(pair.hostRec.copyReceived(), up);
    const Bytes down(3000U, 0x7EU); // more than one record
    EXPECT_TRUE(pair.pHost->send(down));
    Bytes expected = early;
    expected.insert(expected.end(), down.begin(), down.end());
    EXPECT_EQ(pair.clientRec.copyReceived(), expected);
    EXPECT_NE(
        pair.pClient->endpointDescription().find(pKey->fingerprint()),
        std::string::npos
    );
}

/** @brief A transport whose send() a test can make refuse, as a full queue does. */
class RefusingTransport final : public embr::link::ITransport
{
  public:
    explicit RefusingTransport(
        std::shared_ptr<embr::link::ITransport> pInner
    )
    : m_pInner(std::move(pInner))
    {
    }

    bool bRefuse = false;

    void setCallbacks(
        embr::link::TransportCallbacks callbacks
    ) override
    {
        m_pInner->setCallbacks(std::move(callbacks));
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
        return !bRefuse && m_pInner->send(data);
    }

    [[nodiscard]] bool isConnected() const override
    {
        return m_pInner->isConnected();
    }

    [[nodiscard]] std::string endpointDescription() const override
    {
        return m_pInner->endpointDescription();
    }

  private:
    std::shared_ptr<embr::link::ITransport> m_pInner;
};

/** A record that is lost would leave every later one undecipherable. */
TEST(
    SecureTransportTest,
    AFullQueueBelowDoesNotBreakTheChannel
)
{
    const auto pKey = HostKey::fromSecret(filled(0x44U));
    auto [pHostInner, pClientInner] =
        embr::link::InMemoryTransport::createPair();
    const auto pHostQueue   = std::make_shared<RefusingTransport>(pHostInner);
    const auto pClientQueue = std::make_shared<RefusingTransport>(pClientInner);

    EndpointRecorder hostRec; // Outlive the transports, which call them.
    EndpointRecorder clientRec;
    embr::link::SecureHostTransport   host(kIdentity, pHostQueue, pKey, true);
    embr::link::SecureClientTransport client(kIdentity, pClientQueue, "");
    host.setCallbacks(hostRec.makeCallbacks());
    client.setCallbacks(clientRec.makeCallbacks());
    ASSERT_TRUE(host.start());
    ASSERT_TRUE(client.start());
    ASSERT_TRUE(client.isConnected());

    const auto check = [](embr::link::ITransport &from,
                          RefusingTransport &queue, EndpointRecorder &to)
    {
        Bytes accepted;
        for (uint8_t i = 0U; i < 6U; ++i)
        {
            queue.bRefuse = (i == 1U) || (i == 2U) || (i == 3U);
            if (from.send(Bytes{i, i}))
            {
                accepted.insert(accepted.end(), {i, i});
            }
        }
        EXPECT_EQ(to.copyReceived(), accepted);
        EXPECT_EQ(to.disconnectCount, 0);
        EXPECT_LT(accepted.size(), 12U) << "never said that it was full";
    };
    check(client, *pClientQueue, hostRec);
    check(host, *pHostQueue, clientRec);
}

TEST(
    SecureTransportTest,
    AClientReportsEveryConnectionThatEnds
)
{
    auto [pHostInner, pClientInner] = InMemoryTransport::createPair();
    EndpointRecorder      rec; // Outlives the client, which calls it.
    SecureClientTransport client(kIdentity, pClientInner, "");
    client.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(pHostInner->start());

    // The host goes before it has answered.
    ASSERT_TRUE(client.start());
    pHostInner->disconnect("gone during the handshake");
    EXPECT_EQ(rec.connectCount, 0);
    EXPECT_EQ(rec.disconnectCount, 1);
    EXPECT_EQ(rec.lastDisconnectReason, "gone during the handshake");
    EXPECT_FALSE(client.isConnected());
    EXPECT_FALSE(client.send(Bytes{0x01U}));
}

TEST(
    SecureTransportTest,
    AClientReportsARefusedConnection
)
{
    /** @brief A connection that is refused each time it is tried. */
    class RefusedTransport final : public embr::link::ITransport
    {
      public:
        void setCallbacks(
            embr::link::TransportCallbacks callbacks
        ) override
        {
            m_callbacks = std::move(callbacks);
        }
        bool start() override
        {
            m_callbacks.onDisconnected("refused");
            return true;
        }
        void stop() override
        {
        }
        bool send(
            std::span<const uint8_t> /*data*/
        ) override
        {
            return false;
        }
        [[nodiscard]] bool isConnected() const override
        {
            return false;
        }
        [[nodiscard]] std::string endpointDescription() const override
        {
            return "refused";
        }

      private:
        embr::link::TransportCallbacks m_callbacks;
    };

    EndpointRecorder      rec;
    SecureClientTransport client(
        kIdentity, std::make_shared<RefusedTransport>(), ""
    );
    client.setCallbacks(rec.makeCallbacks());
    for (int i = 1; i <= 2; ++i)
    {
        EXPECT_TRUE(client.start());
        EXPECT_EQ(rec.disconnectCount, i);
        EXPECT_EQ(rec.lastDisconnectReason, "refused");
    }
    EXPECT_EQ(rec.connectCount, 0);
    EXPECT_TRUE(client.hostFingerprint().empty());
    EXPECT_EQ(client.endpointDescription(), "refused");
}

TEST(
    SecureTransportTest,
    AHostThatDoesNotSpeakTheProtocolIsReportedOnce
)
{
    auto [pHostInner, pClientInner] = InMemoryTransport::createPair();
    EndpointRecorder      rec;
    SecureClientTransport client(kIdentity, pClientInner, "");
    client.setCallbacks(rec.makeCallbacks());
    ASSERT_TRUE(pHostInner->start());
    ASSERT_TRUE(client.start());

    const Bytes noise(200U, 0xA5U);
    EXPECT_TRUE(pHostInner->send(noise));
    EXPECT_EQ(rec.disconnectCount, 1);
    EXPECT_TRUE(pHostInner->send(noise));
    pHostInner->disconnect("closed after that");
    EXPECT_EQ(rec.disconnectCount, 1);
    EXPECT_EQ(rec.connectCount, 0);
    EXPECT_TRUE(rec.copyReceived().empty());
}

TEST(
    SecureTransportTest,
    BothEndsReportADropAndSendNoMore
)
{
    const auto  pKey = HostKey::fromSecret(filled(0x44U));
    std::string pin  = pKey->fingerprint();
    for (char &c : pin)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const SecurePair pair(pKey, true, true, pin); // either case will do
    pair.start();
    ASSERT_TRUE(pair.pClient->isConnected());

    pair.pClientInner->disconnect("unplugged");
    EXPECT_EQ(pair.clientRec.disconnectCount, 1);
    EXPECT_EQ(pair.hostRec.disconnectCount, 1);
    EXPECT_FALSE(pair.pClient->isConnected());
    EXPECT_FALSE(pair.pHost->isConnected());
    EXPECT_FALSE(pair.pClient->send(Bytes{0x01U}));
    EXPECT_FALSE(pair.pHost->send(Bytes{0x01U}));
}

TEST(
    SecureTransportTest,
    AClientPinnedToAnotherKeyGetsNothing
)
{
    const auto pKey   = HostKey::fromSecret(filled(0x44U));
    const auto pOther = HostKey::fromSecret(filled(0x55U));
    SecurePair pair(pKey, true, true, pOther->fingerprint());
    EXPECT_TRUE(pair.pHost->send(Bytes{0x99U}));
    pair.start();

    EXPECT_EQ(pair.clientRec.connectCount, 0);
    EXPECT_EQ(pair.clientRec.disconnectCount, 1);
    EXPECT_NE(
        pair.clientRec.lastDisconnectReason.find(pKey->fingerprint()),
        std::string::npos
    );
    EXPECT_TRUE(pair.clientRec.copyReceived().empty());
    EXPECT_FALSE(pair.pClient->send(Bytes{0x01U}));
    EXPECT_TRUE(pair.hostRec.copyReceived().empty());
}

TEST(
    SecureTransportTest,
    APlainClientIsRefusedOnlyWhenEncryptionIsRequired
)
{
    const auto  pKey  = HostKey::fromSecret(filled(0x44U));
    const Bytes frame = {0x03U, 0x01U, 0x02U, 0x00U};
    {
        SecurePair pair(pKey, true, false);
        EXPECT_TRUE(pair.pHost->send(Bytes{0x42U}));
        pair.start();
        EXPECT_TRUE(pair.pClient->send(frame));
        EXPECT_EQ(pair.hostRec.disconnectCount, 1);
        EXPECT_FALSE(pair.pHost->isConnected());
        EXPECT_TRUE(pair.hostRec.copyReceived().empty());
        EXPECT_TRUE(pair.clientRec.copyReceived().empty()); // nothing held
                                                            // leaks
    }
    {
        SecurePair pair(pKey, false, false);
        EXPECT_TRUE(pair.pHost->send(Bytes{0x42U}));
        pair.start();
        EXPECT_TRUE(pair.pClient->send(frame));
        EXPECT_EQ(pair.hostRec.disconnectCount, 0);
        EXPECT_EQ(pair.hostRec.copyReceived(), frame);
        EXPECT_EQ(pair.clientRec.copyReceived(), Bytes{0x42U});
        EXPECT_FALSE(pair.pHost->isEncrypted());
    }
}

} // namespace
