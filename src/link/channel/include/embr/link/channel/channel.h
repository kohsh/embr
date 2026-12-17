/**
 * @file channel.h
 * @brief The encrypted channel between a host and its network clients.
 *
 * @defgroup embr_link_channel Link Channel (C11)
 * @brief An encrypted, authenticated byte stream under a product's own
 *        protocol, for network clients (TCP, a browser over WebSocket).
 *
 * The product names its protocol with an `embrLinkChannelIdentity_t`: the
 * magic its hellos start with and a label mixed into the keys, so two
 * products' channels never accept each other.
 *
 * The client opens with a hello (the identity's magic and an ephemeral
 * X25519 key); the host answers with its own ephemeral key and its
 * long-term (static) key. Each side then derives one key per direction from
 * both Diffie-Hellman results and the transcript (keyed BLAKE2b), so only
 * the holder of the host's static secret can read what the client sends,
 * and a past session stays secret even if that key leaks later. Everything
 * after the hellos travels in records:
 *
 * | Bytes | Field |
 * | :-- | :-- |
 * | 2 | plaintext length, little-endian (at most `EMBR_LINK_CHANNEL_MAX_PLAIN`) |
 * | 16 | Poly1305 tag (over the length too) |
 * | n | XChaCha20 ciphertext |
 *
 * Nonces count up from zero in each direction, so a record that is
 * altered, replayed, dropped or reordered fails, and the channel with it.
 * The product's frames run unchanged inside the records.
 *
 * Nothing here allocates or reads a clock or random generator: callers pass
 * 32 random bytes in. Primitives are from Monocypher.
 * @{
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Macros & Constants ================================================== */

/** @brief An X25519 key, secret or public. @since link_channel 1.0.0 */
#define EMBR_LINK_CHANNEL_KEY_SIZE (32U)
/** @brief The length of an identity's magic. @since link_channel 1.0.0 */
#define EMBR_LINK_CHANNEL_MAGIC_SIZE (8U)
/**
 * @brief The client's hello: the magic and its ephemeral public key.
 * @since link_channel 1.0.0
 */
#define EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE                                    \
    (EMBR_LINK_CHANNEL_MAGIC_SIZE + EMBR_LINK_CHANNEL_KEY_SIZE)
/**
 * @brief The host's hello: the magic, its ephemeral and static keys.
 * @since link_channel 1.0.0
 */
#define EMBR_LINK_CHANNEL_HOST_HELLO_SIZE                                      \
    (EMBR_LINK_CHANNEL_MAGIC_SIZE + (2U * EMBR_LINK_CHANNEL_KEY_SIZE))
/** @brief Most plaintext bytes in one record. @since link_channel 1.0.0 */
#define EMBR_LINK_CHANNEL_MAX_PLAIN (1024U)
/**
 * @brief A record's bytes beyond its plaintext: length and tag.
 * @since link_channel 1.0.0
 */
#define EMBR_LINK_CHANNEL_RECORD_OVERHEAD (2U + 16U)
/** @brief The largest record. @since link_channel 1.0.0 */
#define EMBR_LINK_CHANNEL_MAX_RECORD                                           \
    (EMBR_LINK_CHANNEL_MAX_PLAIN + EMBR_LINK_CHANNEL_RECORD_OVERHEAD)
/** @brief A key fingerprint's length in bytes. @since link_channel 1.0.0 */
#define EMBR_LINK_CHANNEL_FINGERPRINT_SIZE (16U)

/* ==== Types =============================================================== */

/** @brief Which end of the channel. @since link_channel 1.0.0 */
typedef enum embrLinkChannelRole
{
    EMBR_LINK_CHANNEL_ROLE_CLIENT = 0U, /**< Sends the first hello. */
    EMBR_LINK_CHANNEL_ROLE_HOST   = 1U, /**< Answers with its static key. */
} embrLinkChannelRole_t;

/** @brief The channel's state. @since link_channel 1.0.0 */
typedef enum embrLinkChannelState
{
    EMBR_LINK_CHANNEL_HANDSHAKING = 0U, /**< Waiting for the peer's hello. */
    EMBR_LINK_CHANNEL_ESTABLISHED = 1U, /**< Records flow both ways. */
    EMBR_LINK_CHANNEL_FAILED      = 2U, /**< A bad hello or record: close. */
} embrLinkChannelState_t;

/**
 * @brief Receives bytes from `embrLinkChannelFeed()` (valid during the call).
 * @since link_channel 1.0.0
 */
typedef void (*embrLinkChannelSink_t)(
    const uint8_t *pData,
    size_t         len,
    void          *pUserData
);

/**
 * @brief Names a product's channel protocol. Keep it in static storage: a
 *        channel refers to it.
 * @since link_channel 1.0.0
 */
typedef struct embrLinkChannelIdentity
{
    /** @brief The first bytes a client sends. Pick bytes that never start
     *         the product's plain protocol, so a host can tell the two
     *         apart (a host transport may serve both). */
    uint8_t     magic[EMBR_LINK_CHANNEL_MAGIC_SIZE];
    const char *pLabel; /**< Mixed into the keys (e.g. "Acme channel v1"). */
} embrLinkChannelIdentity_t;

/**
 * @brief One end of a channel. Treat the fields as private.
 * @since link_channel 1.0.0
 */
typedef struct embrLinkChannel
{
    const embrLinkChannelIdentity_t *pIdentity; /**< The product's protocol. */
    uint8_t                          role;      /**< `embrLinkChannelRole_t`. */
    uint8_t                          state; /**< `embrLinkChannelState_t`. */
    uint8_t ephemeralSecret[EMBR_LINK_CHANNEL_KEY_SIZE];
    uint8_t ephemeralPublic[EMBR_LINK_CHANNEL_KEY_SIZE];
    uint8_t hostSecret[EMBR_LINK_CHANNEL_KEY_SIZE]; /**< Host only. */
    uint8_t
        hostPublic[EMBR_LINK_CHANNEL_KEY_SIZE]; /**< The host's static key. */
    uint8_t  txKey[EMBR_LINK_CHANNEL_KEY_SIZE];
    uint8_t  rxKey[EMBR_LINK_CHANNEL_KEY_SIZE];
    uint64_t txCounter;
    uint64_t rxCounter;
    uint8_t  in[EMBR_LINK_CHANNEL_MAX_RECORD]; /**< A hello or record so far. */
    size_t   inLen;
} embrLinkChannel_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts a client end of @p pIdentity's protocol; @p pRandom (32
 *        random bytes) becomes its
 *        ephemeral secret. Send `embrLinkChannelClientHello()` next.
 * @since link_channel 1.0.0
 */
void embrLinkChannelInitClient(
    embrLinkChannel_t               *pChannel,
    const embrLinkChannelIdentity_t *pIdentity,
    const uint8_t                   *pRandom
);

/**
 * @brief Starts a host end of @p pIdentity's protocol with its static
 *        secret @p pHostSecret and
 *        32 random bytes @p pRandom for its ephemeral key.
 * @since link_channel 1.0.0
 */
void embrLinkChannelInitHost(
    embrLinkChannel_t               *pChannel,
    const embrLinkChannelIdentity_t *pIdentity,
    const uint8_t                   *pHostSecret,
    const uint8_t                   *pRandom
);

/** @brief Writes the client's hello (`EMBR_LINK_CHANNEL_CLIENT_HELLO_SIZE`
 *         bytes) to @p pOut.
 * @since link_channel 1.0.0
 */
void
embrLinkChannelClientHello(const embrLinkChannel_t *pChannel, uint8_t *pOut);

/**
 * @brief Consumes bytes from the peer, in any chunks.
 *
 * The host answers a client's hello through @p onWire. Each record's
 * plaintext goes to @p onPlain.
 * @return The state afterwards; `EMBR_LINK_CHANNEL_FAILED` (for good) on a
 *         bad hello, a weak key or a record that fails to open.
 * @since link_channel 1.0.0
 */
embrLinkChannelState_t embrLinkChannelFeed(
    embrLinkChannel_t    *pChannel,
    const uint8_t        *pData,
    size_t                len,
    embrLinkChannelSink_t onPlain,
    embrLinkChannelSink_t onWire,
    void                 *pUserData
);

/**
 * @brief Seals @p len (at most `EMBR_LINK_CHANNEL_MAX_PLAIN`) bytes into one
 *        record at @p pOut.
 * @return The record's size, or 0 if the channel is not established, @p len
 *         is too long or @p outCap too small.
 * @since link_channel 1.0.0
 */
size_t embrLinkChannelSeal(
    embrLinkChannel_t *pChannel,
    const uint8_t     *pPlain,
    size_t             len,
    uint8_t           *pOut,
    size_t             outCap
);

/** @brief The channel's state. @since link_channel 1.0.0 */
embrLinkChannelState_t
embrLinkChannelGetState(const embrLinkChannel_t *pChannel);

/** @brief The host's static public key (known to a client once its hello
 *         arrives).
 * @since link_channel 1.0.0
 */
const uint8_t *embrLinkChannelHostKey(const embrLinkChannel_t *pChannel);

/** @brief Erases the channel's keys. @since link_channel 1.0.0 */
void embrLinkChannelWipe(embrLinkChannel_t *pChannel);

/**
 * @brief The X25519 public key of secret @p pSecret.
 * @since link_channel 1.0.0
 */
void embrLinkChannelPublicKey(const uint8_t *pSecret, uint8_t *pPublic);

/**
 * @brief A public key's fingerprint, for people to compare: the first
 *        `EMBR_LINK_CHANNEL_FINGERPRINT_SIZE` bytes of its BLAKE2b hash.
 * @since link_channel 1.0.0
 */
void embrLinkChannelFingerprint(const uint8_t *pPublic, uint8_t *pOut);

#ifdef __cplusplus
}
#endif

/** @} */
