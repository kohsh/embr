/**
 * @file frame.c
 * @ingroup embr_codec
 * @brief Framing for a byte stream: COBS(packet || CRC-16) and a delimiter.
 */

/* ==== Library Includes ==================================================== */
#include <embr/codec/cobs.h>
#include <embr/codec/crc16.h>
#include <embr/codec/frame.h>

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Private Types ======================================================= */

/** @brief The bytes to encode: the packet, then its CRC trailer. */
typedef struct
{
    const uint8_t *pPacket;
    size_t         packetLen;
    uint8_t        crc[EMBR_FRAME_CRC_SIZE];
} frameSource_t;

/* ==== Private Function Implementations ==================================== */

static uint8_t
s_sourceByte
(
    const frameSource_t *pSrc,
    size_t               index
)
{
    return (index < pSrc->packetLen) ? pSrc->pPacket[index]
                                     : pSrc->crc[index - pSrc->packetLen];
}

static void
s_processBuffer
(
    embrFrameDecoder_t *pDecoder,
    embrFrameCallback_t pCallback,
    void               *pUserData
)
{
    /* COBS decodes front to back and never writes past what it has read,
     * so the frame decodes in place. */
    size_t decodedLen = 0U;
    if (!embrCobsDecode(
            pDecoder->pBuf, pDecoder->len, pDecoder->pBuf, pDecoder->cap,
            &decodedLen
        ))
    {
        pDecoder->cobsErrors++;
        return;
    }
    if (decodedLen < (pDecoder->minPacketLen + EMBR_FRAME_CRC_SIZE))
    {
        pDecoder->lengthErrors++;
        return;
    }

    const size_t   packetLen = decodedLen - EMBR_FRAME_CRC_SIZE;
    const uint8_t *pPacket   = pDecoder->pBuf;
    const uint16_t expectedCrc =
        (uint16_t)((uint32_t)pPacket[packetLen] |
                   ((uint32_t)pPacket[packetLen + 1U] << 8U));
    if (embrCrc16(pPacket, packetLen) != expectedCrc)
    {
        pDecoder->crcErrors++;
        return;
    }

    pDecoder->framesOk++;
    if (pCallback != NULL)
    {
        pCallback(pPacket, packetLen, pUserData);
    }
}

/* ==== Public Function Implementations ===================================== */

bool
embrFrameEncode
(
    const uint8_t *pPacket,
    size_t         packetLen,
    uint8_t       *pOutBuf,
    size_t         outCap,
    size_t        *pOutLen
)
{
    if ((pPacket == NULL) || (packetLen == 0U) || (pOutBuf == NULL) ||
        (pOutLen == NULL))
    {
        return false;
    }

    const uint16_t      crc = embrCrc16(pPacket, packetLen);
    const frameSource_t src = {
        .pPacket   = pPacket,
        .packetLen = packetLen,
        .crc       = {(uint8_t)(crc & 0xFFU), (uint8_t)((uint32_t)crc >> 8U)},
    };
    const size_t total = packetLen + EMBR_FRAME_CRC_SIZE;

    /* COBS over the packet and its trailer without copying them together,
     * the same encoding as embrCobsEncode(). */
    if (outCap == 0U)
    {
        return false;
    }
    size_t  codeIdx = 0U;
    size_t  outIdx  = 1U;
    uint8_t code    = 1U;
    for (size_t inIdx = 0U; inIdx < total; ++inIdx)
    {
        const uint8_t byte = s_sourceByte(&src, inIdx);
        if (byte != 0U)
        {
            if (outIdx >= outCap)
            {
                return false;
            }
            pOutBuf[outIdx++] = byte;
            code++;
        }
        if ((byte == 0U) || (code == 0xFFU))
        {
            pOutBuf[codeIdx] = code;
            if (outIdx >= outCap)
            {
                return false;
            }
            codeIdx = outIdx++;
            code    = 1U;
        }
    }
    pOutBuf[codeIdx] = code;

    if (outIdx >= outCap)
    {
        return false;
    }
    pOutBuf[outIdx++] = EMBR_FRAME_DELIMITER;
    *pOutLen          = outIdx;
    return true;
}

void
embrFrameDecoderInit
(
    embrFrameDecoder_t *pDecoder,
    uint8_t            *pBuf,
    size_t              cap,
    size_t              minPacketLen
)
{
    if (pDecoder == NULL)
    {
        return;
    }
    (void)memset(pDecoder, 0, sizeof(*pDecoder));
    pDecoder->pBuf         = pBuf;
    pDecoder->cap          = (pBuf == NULL) ? 0U : cap;
    pDecoder->minPacketLen = (minPacketLen == 0U) ? 1U : minPacketLen;
}

void
embrFrameDecoderReset
(
    embrFrameDecoder_t *pDecoder
)
{
    if (pDecoder == NULL)
    {
        return;
    }
    pDecoder->len       = 0U;
    pDecoder->bOverflow = false;
}

void
embrFrameDecoderFeed
(
    embrFrameDecoder_t *pDecoder,
    const uint8_t      *pData,
    size_t              dataLen,
    embrFrameCallback_t pCallback,
    void               *pUserData
)
{
    if ((pDecoder == NULL) || (pData == NULL))
    {
        return;
    }
    for (size_t i = 0U; i < dataLen; ++i)
    {
        const uint8_t byte = pData[i];
        if (byte == EMBR_FRAME_DELIMITER)
        {
            if (!pDecoder->bOverflow && (pDecoder->len > 0U))
            {
                s_processBuffer(pDecoder, pCallback, pUserData);
            }
            pDecoder->bOverflow = false;
            pDecoder->len       = 0U;
        }
        else if (!pDecoder->bOverflow)
        {
            if (pDecoder->len < pDecoder->cap)
            {
                pDecoder->pBuf[pDecoder->len++] = byte;
            }
            else
            {
                pDecoder->bOverflow = true;
                pDecoder->overflowErrors++;
            }
        }
    }
}
