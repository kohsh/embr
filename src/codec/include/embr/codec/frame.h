/**
 * @file frame.h
 * @ingroup embr_codec
 * @brief Framing for a byte stream: each packet travels as
 *        COBS(packet || CRC-16 little-endian) followed by a 0x00 delimiter.
 *
 * The decoder needs no allocation: it accumulates a frame in a buffer the
 * caller gives it, decodes it in place, checks the CRC and hands the packet
 * to a callback. Corrupt, short or oversize frames are dropped and counted,
 * and the stream recovers at the next delimiter.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/codec/cobs.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief The byte that ends every frame. @since codec 1.0.0 */
#define EMBR_FRAME_DELIMITER ((uint8_t)0x00U)

/** @brief The CRC-16 trailer's size, in bytes. @since codec 1.0.0 */
#define EMBR_FRAME_CRC_SIZE ((size_t)2U)

/**
 * @brief The largest frame, delimiter included, for packets of up to
 *        @p maxPacketLen bytes: the size of an encode buffer, and of a
 *        decoder's buffer.
 * @since codec 1.0.0
 */
#define EMBR_FRAME_MAX_ENCODED_SIZE(maxPacketLen)                              \
    (EMBR_COBS_MAX_ENCODED_SIZE((maxPacketLen) + EMBR_FRAME_CRC_SIZE) + 1U)

/* ==== Types =============================================================== */

/**
 * @brief Called with each good packet (CRC removed). @p pPacket is valid
 *        only during the call.
 * @since codec 1.0.0
 */
typedef void (*embrFrameCallback_t)(
    const uint8_t *pPacket,
    size_t         packetLen,
    void          *pUserData
);

/**
 * @brief A stream decoder. Set up with embrFrameDecoderInit().
 * @since codec 1.0.0
 */
typedef struct embrFrameDecoder
{
    /** @brief The caller's buffer, where a frame accumulates and decodes. */
    uint8_t *pBuf;
    /** @brief Its size: EMBR_FRAME_MAX_ENCODED_SIZE(the largest packet). */
    size_t cap;
    /** @brief The shortest packet accepted; shorter ones count as length errors. */
    size_t minPacketLen;
    /** @brief Bytes accumulated in @c pBuf. */
    size_t len;
    /** @brief True while discarding an oversize frame until the next delimiter. */
    bool bOverflow;
    /** @brief Good frames handed to the callback. */
    uint32_t framesOk;
    /** @brief Frames whose CRC didn't match. */
    uint32_t crcErrors;
    /** @brief Frames that weren't valid COBS. */
    uint32_t cobsErrors;
    /** @brief Frames shorter than @c minPacketLen plus the CRC. */
    uint32_t lengthErrors;
    /** @brief Frames longer than @c pBuf, dropped. */
    uint32_t overflowErrors;
} embrFrameDecoder_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Frames @p pPacket into @p pOutBuf: COBS of the packet and its
 *        CRC-16, then the delimiter.
 * @return false on a NULL pointer, an empty packet or too small a buffer
 *         (EMBR_FRAME_MAX_ENCODED_SIZE(packetLen) always fits).
 * @since codec 1.0.0
 */
bool embrFrameEncode(
    const uint8_t *pPacket,
    size_t         packetLen,
    uint8_t       *pOutBuf,
    size_t         outCap,
    size_t        *pOutLen
);

/**
 * @brief Sets up a decoder, and zeroes its counters.
 * @param pDecoder     The decoder.
 * @param pBuf         The caller's buffer, kept for the decoder's life.
 * @param cap          Its size: EMBR_FRAME_MAX_ENCODED_SIZE(the largest packet).
 * @param minPacketLen The shortest packet to accept (at least 1).
 * @since codec 1.0.0
 */
void embrFrameDecoderInit(
    embrFrameDecoder_t *pDecoder,
    uint8_t            *pBuf,
    size_t              cap,
    size_t              minPacketLen
);

/**
 * @brief Drops a partly received frame; the counters stay.
 * @since codec 1.0.0
 */
void embrFrameDecoderReset(embrFrameDecoder_t *pDecoder);

/**
 * @brief Feeds received bytes; calls @p pCallback once for each good packet
 *        they complete.
 * @since codec 1.0.0
 */
void embrFrameDecoderFeed(
    embrFrameDecoder_t *pDecoder,
    const uint8_t      *pData,
    size_t              dataLen,
    embrFrameCallback_t pCallback,
    void               *pUserData
);

#ifdef __cplusplus
}
#endif
