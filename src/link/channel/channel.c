/**
 * @file channel.c
 * @ingroup embr_link_channel
 * @brief The encrypted channel: hellos, key agreement and records.
 */

/* ==== Application Includes ================================================ */
#include <embr/link/channel/channel.h>

/* ==== Library Includes ==================================================== */
#include <monocypher.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Macros & Constants ================================================== */

/** @brief Monocypher's nonce and tag sizes. */
#define EMBR_LINK_CHANNEL_NONCE_SIZE (24U)
#define EMBR_LINK_CHANNEL_TAG_SIZE   (16U)
/** @brief Bytes of hashed transcript that key the key derivation. */
#define EMBR_LINK_CHANNEL_TRANSCRIPT_SIZE (64U)

/* ==== Forward Declarations ================================================ */

static bool s_deriveKeys(
    embrLinkChannel_t *pChannel,
    const uint8_t     *pPeerEphemeral,
    const uint8_t     *pClientHello,
    const uint8_t     *pHostHello
);
static void s_hostHello(const embrLinkChannel_t *pChannel, uint8_t *pOut);
static void s_nonce(uint64_t counter, uint8_t *pNonce);
static embrLinkChannelState_t s_fail(embrLinkChannel_t *pChannel);
static size_t                 s_needed(const embrLinkChannel_t *pChannel);
static bool                   s_consume(
    embrLinkChannel_t    *pChannel,
    embrLinkChannelSink_t onPlain,
    embrLinkChannelSink_t onWire,
    void                 *pUserData
);

/* ==== Public Function Implementations ===================================== */

void
embrLinkChannelInitClient
(
    embrLinkChannel_t               *pChannel,
    const embrLinkChannelIdentity_t *pIdentity,
    const uint8_t                   *pRandom
)
{
    memset(pChannel, 0, sizeof(*pChannel));
    pChannel->pIdentity = pIdentity;
    pChannel->role      = (uint8_t)EMBR_LINK_CHANNEL_ROLE_CLIENT;
    memcpy(pChannel->ephemeralSecret, pRandom, EMBR_LINK_CHANNEL_KEY_SIZE);
    crypto_x25519_public_key(
        pChannel->ephemeralPublic, pChannel->ephemeralSecret
    );
}

void
embrLinkChannelInitHost
(
    embrLinkChannel_t               *pChannel,
    const embrLinkChannelIdentity_t *pIdentity,
    const uint8_t                   *pHostSecret,
    const uint8_t                   *pRandom
)
{
    memset(pChannel, 0, sizeof(*pChannel));
    pChannel->pIdentity = pIdentity;
    pChannel->role      = (uint8_t)EMBR_LINK_CHANNEL_ROLE_HOST;
    memcpy(pChannel->hostSecret, pHostSecret, EMBR_LINK_CHANNEL_KEY_SIZE);
    crypto_x25519_public_key(pChannel->hostPublic, pChannel->hostSecret);
    memcpy(pChannel->ephemeralSecret, pRandom, EMBR_LINK_CHANNEL_KEY_SIZE);
    crypto_x25519_public_key(
        pChannel->ephemeralPublic, pChannel->ephemeralSecret
    );
}

void
embrLinkChannelClientHello
(
    const embrLinkChannel_t *pChannel,
    uint8_t                 *pOut
)
{
    memcpy(pOut, pChannel->pIdentity->magic, EMBR_LINK_CHANNEL_MAGIC_SIZE);
    memcpy(
        &pOut[EMBR_LINK_CHANNEL_MAGIC_SIZE], pChannel->ephemeralPublic,
        EMBR_LINK_CHANNEL_KEY_SIZE
    );
}

embrLinkChannelState_t
embrLinkChannelFeed
(
    embrLinkChannel_t    *pChannel,
    const uint8_t        *pData,
    size_t                len,
    embrLinkChannelSink_t onPlain,
    embrLinkChannelSink_t onWire,
    void                 *pUserData
)
{
    size_t at = 0U;
    while ((at < len) && (pChannel->state != (uint8_t)EMBR_LINK_CHANNEL_FAILED))
    {
        const size_t needed = s_needed(pChannel);
        size_t       take   = needed - pChannel->inLen;
        if (take > (len - at))
        {
            take = len - at;
        }
        memcpy(&pChannel->in[pChannel->inLen], &pData[at], take);
        pChannel->inLen += take;
        at              += take;
        if (pChannel->inLen < needed)
        {
            continue; // A record's length is known once two bytes are in.
        }
        if ((pChannel->inLen == s_needed(pChannel)) &&
            !s_consume(pChannel, onPlain, onWire, pUserData))
        {
            return s_fail(pChannel);
        }
    }
    return (embrLinkChannelState_t)pChannel->state;
}

size_t
embrLinkChannelSeal
(
    embrLinkChannel_t *pChannel,
    const uint8_t     *pPlain,
    size_t             len,
    uint8_t           *pOut,
    size_t             outCap
)
{
    if ((pChannel->state != (uint8_t)EMBR_LINK_CHANNEL_ESTABLISHED) ||
        (len > EMBR_LINK_CHANNEL_MAX_PLAIN) ||
        (outCap < (len + EMBR_LINK_CHANNEL_RECORD_OVERHEAD)))
    {
        return 0U;
    }
    pOut[0] = (uint8_t)(len & 0xFFU);
    pOut[1] = (uint8_t)((len >> 8U) & 0xFFU);
    uint8_t nonce[EMBR_LINK_CHANNEL_NONCE_SIZE];
    s_nonce(pChannel->txCounter, nonce);
    pChannel->txCounter++;
    crypto_aead_lock(
        &pOut[EMBR_LINK_CHANNEL_RECORD_OVERHEAD], &pOut[2], pChannel->txKey,
        nonce, pOut, 2U, pPlain, len
    );
    return len + EMBR_LINK_CHANNEL_RECORD_OVERHEAD;
}

embrLinkChannelState_t
embrLinkChannelGetState
(
    const embrLinkChannel_t *pChannel
)
{
    return (embrLinkChannelState_t)pChannel->state;
}

const uint8_t *
embrLinkChannelHostKey
(
    const embrLinkChannel_t *pChannel
)
{
    return pChannel->hostPublic;
}

void
embrLinkChannelWipe
(
    embrLinkChannel_t *pChannel
)
{
    crypto_wipe(pChannel, sizeof(*pChannel));
}

void
embrLinkChannelPublicKey
(
    const uint8_t *pSecret,
    uint8_t       *pPublic
)
{
    crypto_x25519_public_key(pPublic, pSecret);
}

void
embrLinkChannelFingerprint
(
    const uint8_t *pPublic,
    uint8_t       *pOut
)
{
    crypto_blake2b(
        pOut, EMBR_LINK_CHANNEL_FINGERPRINT_SIZE, pPublic,
        EMBR_LINK_CHANNEL_KEY_SIZE
    );
}

/* ==== Static Function Implementations ===================================== */

/** @brief How many bytes the current hello or record takes. */
static size_t
s_needed
(
    const embrLinkChannel_t *pChannel
)
{
    if (pChannel->state == (uint8_t)EMBR_LINK_CHANNEL_HANDSHAKING)
    {
        return (pChannel->role == (uint8_t)EMBR_LINK_CHANNEL_ROLE_HOST)
                   ? EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE
                   : EMBR_LINK_CHANNEL_HOST_HELLO_SIZE;
    }
    if (pChannel->inLen < 2U)
    {
        return 2U;
    }
    const size_t plain =
        (size_t)pChannel->in[0] | ((size_t)pChannel->in[1] << 8U);
    // Too long: claim only what is in, so the caller's check fails it.
    return (plain > EMBR_LINK_CHANNEL_MAX_PLAIN)
               ? pChannel->inLen
               : (plain + EMBR_LINK_CHANNEL_RECORD_OVERHEAD);
}

/** @brief Handles the complete hello or record in `in`. */
static bool
s_consume
(
    embrLinkChannel_t    *pChannel,
    embrLinkChannelSink_t onPlain,
    embrLinkChannelSink_t onWire,
    void                 *pUserData
)
{
    const size_t inLen = pChannel->inLen;
    pChannel->inLen    = 0U;
    if (pChannel->state == (uint8_t)EMBR_LINK_CHANNEL_HANDSHAKING)
    {
        if (memcmp(
                pChannel->in, pChannel->pIdentity->magic,
                EMBR_LINK_CHANNEL_MAGIC_SIZE
            ) != 0)
        {
            return false;
        }
        const uint8_t *pPeerEphemeral =
            &pChannel->in[EMBR_LINK_CHANNEL_MAGIC_SIZE];
        if (pChannel->role == (uint8_t)EMBR_LINK_CHANNEL_ROLE_HOST)
        {
            uint8_t hello[EMBR_LINK_CHANNEL_HOST_HELLO_SIZE];
            s_hostHello(pChannel, hello);
            if (!s_deriveKeys(pChannel, pPeerEphemeral, pChannel->in, hello))
            {
                return false;
            }
            if (onWire != NULL)
            {
                onWire(hello, sizeof(hello), pUserData);
            }
            return true;
        }
        memcpy(
            pChannel->hostPublic, &pPeerEphemeral[EMBR_LINK_CHANNEL_KEY_SIZE],
            EMBR_LINK_CHANNEL_KEY_SIZE
        );
        uint8_t hello[EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE];
        embrLinkChannelClientHello(pChannel, hello);
        return s_deriveKeys(pChannel, pPeerEphemeral, hello, pChannel->in);
    }

    if (inLen < EMBR_LINK_CHANNEL_RECORD_OVERHEAD)
    {
        return false; // The length was too long.
    }
    const size_t plain = inLen - EMBR_LINK_CHANNEL_RECORD_OVERHEAD;
    uint8_t      nonce[EMBR_LINK_CHANNEL_NONCE_SIZE];
    s_nonce(pChannel->rxCounter, nonce);
    uint8_t *pText = &pChannel->in[EMBR_LINK_CHANNEL_RECORD_OVERHEAD];
    if (crypto_aead_unlock(
            pText, &pChannel->in[2], pChannel->rxKey, nonce, pChannel->in, 2U,
            pText, plain
        ) != 0)
    {
        return false;
    }
    pChannel->rxCounter++;
    if ((plain > 0U) && (onPlain != NULL))
    {
        onPlain(pText, plain, pUserData);
    }
    return true;
}

/** @brief The host's hello: magic, ephemeral key, static key. */
static void
s_hostHello
(
    const embrLinkChannel_t *pChannel,
    uint8_t                 *pOut
)
{
    memcpy(pOut, pChannel->pIdentity->magic, EMBR_LINK_CHANNEL_MAGIC_SIZE);
    memcpy(
        &pOut[EMBR_LINK_CHANNEL_MAGIC_SIZE], pChannel->ephemeralPublic,
        EMBR_LINK_CHANNEL_KEY_SIZE
    );
    memcpy(
        &pOut[EMBR_LINK_CHANNEL_MAGIC_SIZE + EMBR_LINK_CHANNEL_KEY_SIZE],
        pChannel->hostPublic, EMBR_LINK_CHANNEL_KEY_SIZE
    );
}

/**
 * @brief Both Diffie-Hellman results (ephemeral with ephemeral, and the
 *        client's ephemeral with the host's static key), keyed by the
 *        transcript, become one key per direction.
 */
static bool
s_deriveKeys
(
    embrLinkChannel_t *pChannel,
    const uint8_t     *pPeerEphemeral,
    const uint8_t     *pClientHello,
    const uint8_t     *pHostHello
)
{
    static const uint8_t zero[EMBR_LINK_CHANNEL_KEY_SIZE] = {0};
    const bool bHost = (pChannel->role == (uint8_t)EMBR_LINK_CHANNEL_ROLE_HOST);

    uint8_t shared[2U * EMBR_LINK_CHANNEL_KEY_SIZE];
    crypto_x25519(shared, pChannel->ephemeralSecret, pPeerEphemeral);
    if (bHost)
    {
        crypto_x25519(
            &shared[EMBR_LINK_CHANNEL_KEY_SIZE], pChannel->hostSecret,
            pPeerEphemeral
        );
    }
    else
    {
        crypto_x25519(
            &shared[EMBR_LINK_CHANNEL_KEY_SIZE], pChannel->ephemeralSecret,
            pChannel->hostPublic
        );
    }
    // A key of small order gives an all-zero result: refuse it.
    const bool bWeak =
        (crypto_verify32(shared, zero) == 0) ||
        (crypto_verify32(&shared[EMBR_LINK_CHANNEL_KEY_SIZE], zero) == 0);

    uint8_t            transcript[EMBR_LINK_CHANNEL_TRANSCRIPT_SIZE];
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, sizeof(transcript));
    crypto_blake2b_update(
        &ctx, (const uint8_t *)pChannel->pIdentity->pLabel,
        strlen(pChannel->pIdentity->pLabel)
    );
    crypto_blake2b_update(
        &ctx, pClientHello, EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE
    );
    crypto_blake2b_update(&ctx, pHostHello, EMBR_LINK_CHANNEL_HOST_HELLO_SIZE);
    crypto_blake2b_final(&ctx, transcript);

    uint8_t keys[2U * EMBR_LINK_CHANNEL_KEY_SIZE];
    // The transcript is the key, the shared secrets the message.
    // NOLINTNEXTLINE(readability-suspicious-call-argument)
    crypto_blake2b_keyed(
        keys, sizeof(keys), transcript, sizeof(transcript), shared,
        sizeof(shared)
    );
    const uint8_t *pClientToHost = keys;
    const uint8_t *pHostToClient = &keys[EMBR_LINK_CHANNEL_KEY_SIZE];
    memcpy(
        pChannel->txKey, bHost ? pHostToClient : pClientToHost,
        EMBR_LINK_CHANNEL_KEY_SIZE
    );
    memcpy(
        pChannel->rxKey, bHost ? pClientToHost : pHostToClient,
        EMBR_LINK_CHANNEL_KEY_SIZE
    );
    crypto_wipe(shared, sizeof(shared));
    crypto_wipe(keys, sizeof(keys));
    crypto_wipe(pChannel->ephemeralSecret, EMBR_LINK_CHANNEL_KEY_SIZE);
    if (bWeak)
    {
        return false;
    }
    pChannel->state = (uint8_t)EMBR_LINK_CHANNEL_ESTABLISHED;
    return true;
}

/** @brief A record's nonce: its counter, little-endian, then zeros. */
static void
s_nonce
(
    uint64_t counter,
    uint8_t *pNonce
)
{
    memset(pNonce, 0, EMBR_LINK_CHANNEL_NONCE_SIZE);
    for (size_t i = 0U; i < 8U; i++)
    {
        pNonce[i] = (uint8_t)((counter >> (8U * i)) & 0xFFU);
    }
}

/** @brief Fails the channel for good, erasing its keys. */
static embrLinkChannelState_t
s_fail
(
    embrLinkChannel_t *pChannel
)
{
    crypto_wipe(pChannel->txKey, EMBR_LINK_CHANNEL_KEY_SIZE);
    crypto_wipe(pChannel->rxKey, EMBR_LINK_CHANNEL_KEY_SIZE);
    pChannel->state = (uint8_t)EMBR_LINK_CHANNEL_FAILED;
    pChannel->inLen = 0U;
    return EMBR_LINK_CHANNEL_FAILED;
}
