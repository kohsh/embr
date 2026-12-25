/**
 * @file f10_channel.cpp
 * @brief F-10 fuzzer: Embr Link encrypted channel handshake, record ordering,
 *        and tamper rejection.
 */

/* ==== Library Includes ==================================================== */
#include <embr/link/channel/channel.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

const embrLinkChannelIdentity_t kIdentity = {
    .magic  = {0x00U, 0x00U, 'F', 'U', 'Z', 'Z', '0', '1'},
    .pLabel = "Embr fuzz channel v1",
};

struct FeedSink
{
    embrLinkChannel_t   *pChannel = nullptr;
    std::vector<uint8_t> plain;
    std::vector<uint8_t> wire;

    static void onPlain(
        const uint8_t *pData,
        size_t         len,
        void          *pUserData
    )
    {
        auto *pSelf = static_cast<FeedSink *>(pUserData);
        if (embrLinkChannelGetState(pSelf->pChannel) !=
            EMBR_LINK_CHANNEL_ESTABLISHED)
        {
            std::abort();
        }
        pSelf->plain.insert(pSelf->plain.end(), pData, pData + len);
    }

    static void onWire(
        const uint8_t *pData,
        size_t         len,
        void          *pUserData
    )
    {
        auto *pSelf = static_cast<FeedSink *>(pUserData);
        pSelf->wire.insert(pSelf->wire.end(), pData, pData + len);
    }
};

std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE>
makeKeyBytes
(
    FuzzedDataProvider &fdp,
    uint8_t             fallbackByte
)
{
    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> key{};
    const auto bytes = fdp.ConsumeBytes<uint8_t>(key.size());
    key.fill(fallbackByte);
    if (!bytes.empty())
    {
        std::memcpy(key.data(), bytes.data(), bytes.size());
    }
    key[0] |= 1U;
    return key;
}

bool
establishPair
(
    embrLinkChannel_t  &client,
    embrLinkChannel_t  &host,
    FuzzedDataProvider &fdp
)
{
    const auto hostSecret   = makeKeyBytes(fdp, 0x11U);
    const auto hostRandom   = makeKeyBytes(fdp, 0x22U);
    const auto clientRandom = makeKeyBytes(fdp, 0x33U);

    embrLinkChannelInitHost(
        &host, &kIdentity, hostSecret.data(), hostRandom.data()
    );
    embrLinkChannelInitClient(&client, &kIdentity, clientRandom.data());

    std::array<uint8_t, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE> clientHello{};
    embrLinkChannelClientHello(&client, clientHello.data());

    FeedSink hostSink{.pChannel = &host, .plain = {}, .wire = {}};
    if (embrLinkChannelFeed(
            &host, clientHello.data(), clientHello.size(), &FeedSink::onPlain,
            &FeedSink::onWire, &hostSink
        ) != EMBR_LINK_CHANNEL_ESTABLISHED)
    {
        return false;
    }
    if (!hostSink.plain.empty() ||
        (hostSink.wire.size() != EMBR_LINK_CHANNEL_HOST_HELLO_SIZE))
    {
        std::abort();
    }

    FeedSink clientSink{.pChannel = &client, .plain = {}, .wire = {}};
    if (embrLinkChannelFeed(
            &client, hostSink.wire.data(), hostSink.wire.size(),
            &FeedSink::onPlain, &FeedSink::onWire, &clientSink
        ) != EMBR_LINK_CHANNEL_ESTABLISHED)
    {
        return false;
    }
    if (!clientSink.plain.empty())
    {
        std::abort();
    }

    std::array<uint8_t, EMBR_LINK_CHANNEL_KEY_SIZE> expectedPub{};
    embrLinkChannelPublicKey(hostSecret.data(), expectedPub.data());
    if (std::memcmp(
            embrLinkChannelHostKey(&client), expectedPub.data(),
            expectedPub.size()
        ) != 0)
    {
        std::abort();
    }
    return true;
}

std::vector<uint8_t>
sealRecord
(
    embrLinkChannel_t          &channel,
    const std::vector<uint8_t> &plain
)
{
    std::vector<uint8_t> rec(plain.size() + EMBR_LINK_CHANNEL_RECORD_OVERHEAD);
    const size_t         n = embrLinkChannelSeal(
        &channel, plain.empty() ? nullptr : plain.data(), plain.size(),
        rec.data(), rec.size()
    );
    if (n != rec.size())
    {
        std::abort();
    }
    return rec;
}

void
feedChunked
(
    embrLinkChannel_t          &channel,
    const std::vector<uint8_t> &wire,
    FeedSink                   &sink,
    FuzzedDataProvider         &fdp
)
{
    size_t pos = 0U;
    while (pos < wire.size())
    {
        const auto chunk = fdp.ConsumeIntegralInRange<size_t>(
            1U, std::min<size_t>(64U, wire.size() - pos)
        );
        (void)embrLinkChannelFeed(
            &channel, &wire[pos], chunk, &FeedSink::onPlain, &FeedSink::onWire,
            &sink
        );
        pos += chunk;
    }
}

void
testRawBeforeHandshake
(
    FuzzedDataProvider &fdp
)
{
    const auto hostSecret   = makeKeyBytes(fdp, 0x44U);
    const auto hostRandom   = makeKeyBytes(fdp, 0x55U);
    const auto clientRandom = makeKeyBytes(fdp, 0x66U);

    embrLinkChannel_t ch{};
    if (fdp.ConsumeBool())
    {
        embrLinkChannelInitHost(
            &ch, &kIdentity, hostSecret.data(), hostRandom.data()
        );
    }
    else
    {
        embrLinkChannelInitClient(&ch, &kIdentity, clientRandom.data());
    }

    const auto rawLen = fdp.ConsumeIntegralInRange<size_t>(0U, 160U);
    const auto raw    = fdp.ConsumeBytes<uint8_t>(rawLen);
    FeedSink   sink{.pChannel = &ch, .plain = {}, .wire = {}};
    feedChunked(ch, raw, sink, fdp);
    if (!sink.plain.empty())
    {
        std::abort();
    }
    if (embrLinkChannelGetState(&ch) == EMBR_LINK_CHANNEL_FAILED)
    {
        std::array<uint8_t, 32U> dummy{};
        if (embrLinkChannelSeal(&ch, dummy.data(), 1U, dummy.data(), 32U) != 0U)
        {
            std::abort();
        }
        const auto after = embrLinkChannelFeed(
            &ch, raw.data(), raw.size(), &FeedSink::onPlain, &FeedSink::onWire,
            &sink
        );
        if ((after != EMBR_LINK_CHANNEL_FAILED) || !sink.plain.empty())
        {
            std::abort();
        }
    }
    embrLinkChannelWipe(&ch);
}

void
checkPrefix
(
    const std::vector<uint8_t> &got,
    const std::vector<uint8_t> &expected
)
{
    if ((got.size() > expected.size()) ||
        !std::equal(got.begin(), got.end(), expected.begin()))
    {
        std::abort();
    }
}

void
testTamperAfterHandshake
(
    FuzzedDataProvider &fdp
)
{
    embrLinkChannel_t client{};
    embrLinkChannel_t host{};
    if (!establishPair(client, host, fdp))
    {
        return;
    }

    const auto count = fdp.ConsumeIntegralInRange<size_t>(2U, 5U);
    std::vector<std::vector<uint8_t>> records;
    std::vector<uint8_t>              expectedPrefix;
    for (size_t i = 0U; i < count; ++i)
    {
        const auto len   = fdp.ConsumeIntegralInRange<size_t>(1U, 128U);
        const auto plain = fdp.ConsumeBytes<uint8_t>(len);
        const auto rec   = sealRecord(client, plain);
        records.push_back(rec);
        expectedPrefix.insert(expectedPrefix.end(), plain.begin(), plain.end());
    }

    // Deliver the first k untampered records, then inject tampering/replay/reorder.
    const auto goodPrefix =
        fdp.ConsumeIntegralInRange<size_t>(0U, records.size() - 1U);
    FeedSink hostSink{.pChannel = &host, .plain = {}, .wire = {}};
    for (size_t i = 0U; i < goodPrefix; ++i)
    {
        feedChunked(host, records[i], hostSink, fdp);
        if (embrLinkChannelGetState(&host) != EMBR_LINK_CHANNEL_ESTABLISHED)
        {
            std::abort();
        }
    }
    checkPrefix(hostSink.plain, expectedPrefix);
    const size_t plainBeforeFault = hostSink.plain.size();

    const auto faultMode = fdp.ConsumeIntegralInRange<uint8_t>(0U, 3U);
    std::vector<uint8_t> badWire;
    if (faultMode == 0U)
    {
        // Bit flip inside record; if length grew, supply trailing bytes so
        // the tampered record finishes and must fail authentication.
        badWire = records[goodPrefix];
        const auto idx =
            fdp.ConsumeIntegralInRange<size_t>(0U, badWire.size() - 1U);
        badWire[idx]          ^= fdp.ConsumeIntegralInRange<uint8_t>(1U, 0xFFU);
        const size_t declared  = static_cast<size_t>(badWire[0]) |
                                 (static_cast<size_t>(badWire[1]) << 8U);
        if (declared <= EMBR_LINK_CHANNEL_MAX_PLAIN)
        {
            const size_t needed = declared + EMBR_LINK_CHANNEL_RECORD_OVERHEAD;
            if (badWire.size() < needed)
            {
                badWire.resize(needed, 0x55U);
            }
        }
    }
    else if ((faultMode == 1U) && (goodPrefix > 0U))
    {
        // Replay an earlier record.
        badWire = records[goodPrefix - 1U];
    }
    else if ((faultMode == 2U) && ((goodPrefix + 1U) < records.size()))
    {
        // Reorder: feed next record before current.
        badWire = records[goodPrefix + 1U];
    }
    else
    {
        // Truncate record, then feed another record (plus padding if needed
        // so the truncated record's length completes and fails).
        badWire              = records[goodPrefix];
        const size_t origLen = badWire.size();
        badWire.resize(std::max<size_t>(2U, origLen / 2U));
        const auto &extra = records.back();
        badWire.insert(badWire.end(), extra.begin(), extra.end());
        if (badWire.size() < origLen)
        {
            badWire.resize(origLen, 0xAAU);
        }
    }

    feedChunked(host, badWire, hostSink, fdp);
    if (embrLinkChannelGetState(&host) != EMBR_LINK_CHANNEL_FAILED)
    {
        std::abort();
    }
    if (hostSink.plain.size() != plainBeforeFault)
    {
        std::abort();
    }
    checkPrefix(hostSink.plain, expectedPrefix);

    // Must remain FAILED for good even if valid records follow.
    if ((goodPrefix + 1U) < records.size())
    {
        feedChunked(host, records[goodPrefix + 1U], hostSink, fdp);
        if ((embrLinkChannelGetState(&host) != EMBR_LINK_CHANNEL_FAILED) ||
            (hostSink.plain.size() != plainBeforeFault))
        {
            std::abort();
        }
    }
    std::array<uint8_t, 64U> out{};
    if (embrLinkChannelSeal(&host, out.data(), 1U, out.data(), out.size()) !=
        0U)
    {
        std::abort();
    }

    embrLinkChannelWipe(&client);
    embrLinkChannelWipe(&host);
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    testRawBeforeHandshake(fdp);

    // Untampered bidirectional delivery in arbitrary chunks.
    {
        embrLinkChannel_t client{};
        embrLinkChannel_t host{};
        if (establishPair(client, host, fdp))
        {
            std::vector<uint8_t> wireToHost;
            std::vector<uint8_t> expectedToHost;
            std::vector<uint8_t> wireToClient;
            std::vector<uint8_t> expectedToClient;

            const auto nMsgs = fdp.ConsumeIntegralInRange<size_t>(1U, 6U);
            for (size_t i = 0U; i < nMsgs; ++i)
            {
                const auto cLen = fdp.ConsumeIntegralInRange<size_t>(
                    0U, EMBR_LINK_CHANNEL_MAX_PLAIN
                );
                const auto cPlain = fdp.ConsumeBytes<uint8_t>(cLen);
                const auto cRec   = sealRecord(client, cPlain);
                wireToHost.insert(wireToHost.end(), cRec.begin(), cRec.end());
                expectedToHost.insert(
                    expectedToHost.end(), cPlain.begin(), cPlain.end()
                );

                const auto hLen = fdp.ConsumeIntegralInRange<size_t>(
                    0U, EMBR_LINK_CHANNEL_MAX_PLAIN
                );
                const auto hPlain = fdp.ConsumeBytes<uint8_t>(hLen);
                const auto hRec   = sealRecord(host, hPlain);
                wireToClient.insert(
                    wireToClient.end(), hRec.begin(), hRec.end()
                );
                expectedToClient.insert(
                    expectedToClient.end(), hPlain.begin(), hPlain.end()
                );
            }

            FeedSink hostSink{.pChannel = &host, .plain = {}, .wire = {}};
            feedChunked(host, wireToHost, hostSink, fdp);
            if ((embrLinkChannelGetState(&host) !=
                 EMBR_LINK_CHANNEL_ESTABLISHED) ||
                (hostSink.plain != expectedToHost))
            {
                std::abort();
            }

            FeedSink clientSink{.pChannel = &client, .plain = {}, .wire = {}};
            feedChunked(client, wireToClient, clientSink, fdp);
            if ((embrLinkChannelGetState(&client) !=
                 EMBR_LINK_CHANNEL_ESTABLISHED) ||
                (clientSink.plain != expectedToClient))
            {
                std::abort();
            }

            embrLinkChannelWipe(&client);
            embrLinkChannelWipe(&host);
        }
    }

    testTamperAfterHandshake(fdp);
    return 0;
}
