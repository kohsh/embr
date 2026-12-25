/**
 * @file f04_host_replies.cpp
 * @brief F-04 fuzzer: hostile device `GET_INFO` / `STATUS` replies to
 *        `BootloaderClient`, `embrBootInfoDecode()`, and
 *        `embrBootInfoForEachTlv()`.
 */

/* ==== Application Includes ================================================ */
#include "BootFrameOracle.h"

/* ==== Library Includes ==================================================== */
#include <embr/boot/protocol/bl_frame.h>
#include <embr/boot/protocol/bl_info.h>
#include <embr/boot/protocol/bl_protocol.h>
#include <embr/boot/update/BootloaderClient.h>
#include <embr/boot/update/ByteTransport.h>
#include <fuzzer/FuzzedDataProvider.h>

/* ==== Standard Library Includes =========================================== */
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <vector>

namespace
{

using embr::boot::BadResponse;
using embr::boot::BootloaderClient;
using embr::boot::BootloaderInfo;
using embr::boot::ClientOptions;
using embr::boot::ResponseTimeout;
using embr::boot::TransportClosed;
using embr::boot::fuzz::oracleBootFrameEncode;
using embr::boot::fuzz::oracleReadU16;
using embr::boot::fuzz::oracleReadU32;

class HostileReplyTransport : public embr::boot::ByteTransport
{
  public:
    explicit HostileReplyTransport(
        std::vector<uint8_t> replyPayload,
        bool                 bWrapInValidFrame,
        std::vector<uint8_t> prefixNoise,
        bool                 bTimeout
    )
    : m_replyPayload(std::move(replyPayload)),
      m_bWrapInValidFrame(bWrapInValidFrame),
      m_prefixNoise(std::move(prefixNoise)), m_bTimeout(bTimeout)
    {
    }

    void write(
        std::span<const uint8_t> data
    ) override
    {
        if (m_bTimeout)
        {
            return;
        }
        // Extract the request's type and seq so valid frames match them.
        struct ReqInfo
        {
            bool    found = false;
            uint8_t type  = 0U;
            uint8_t seq   = 0U;
        } req;
        embrBootDecoder_t dec{};
        embrBootDecoderInit(&dec);
        embrBootDecoderFeed(
            &dec, data.data(), data.size(),
            [](const embrBootFrame_t *pFrame, void *pUser)
            {
                auto *pReq  = static_cast<ReqInfo *>(pUser);
                pReq->found = true;
                pReq->type  = pFrame->type;
                pReq->seq   = pFrame->seq;
            },
            &req
        );

        m_rx.insert(m_rx.end(), m_prefixNoise.begin(), m_prefixNoise.end());
        if (m_bWrapInValidFrame && req.found)
        {
            const auto respType =
                static_cast<uint8_t>(req.type | EMBR_BOOT_RESPONSE_BIT);
            const auto framed =
                oracleBootFrameEncode(respType, req.seq, m_replyPayload);
            m_rx.insert(m_rx.end(), framed.begin(), framed.end());
        }
        else
        {
            m_rx.insert(
                m_rx.end(), m_replyPayload.begin(), m_replyPayload.end()
            );
        }
    }

    size_t read(
        std::span<uint8_t> buffer,
        std::chrono::milliseconds /*timeout*/
    ) override
    {
        if (m_rx.empty())
        {
            return 0U;
        }
        const size_t n = std::min<size_t>(buffer.size(), m_rx.size());
        std::copy_n(m_rx.begin(), n, buffer.begin());
        m_rx.erase(m_rx.begin(), m_rx.begin() + static_cast<std::ptrdiff_t>(n));
        return n;
    }

    void sleep(
        std::chrono::milliseconds /*duration*/
    ) override
    {
    }

  private:
    std::vector<uint8_t> m_replyPayload;
    bool                 m_bWrapInValidFrame;
    std::vector<uint8_t> m_prefixNoise;
    bool                 m_bTimeout;
    std::deque<uint8_t>  m_rx;
};

struct OracleTlv
{
    uint8_t              type = 0U;
    std::vector<uint8_t> data;
};

bool
oracleInfoDecode
(
    const std::vector<uint8_t> &body,
    embrBootInfo_t             &out
)
{
    if (body.size() < EMBR_BOOT_INFO_PREFIX_SIZE)
    {
        return false;
    }
    const uint16_t prefixLen = oracleReadU16(&body[4]);
    if ((prefixLen < EMBR_BOOT_INFO_PREFIX_SIZE) || (prefixLen > body.size()))
    {
        return false;
    }
    out.protocolMajor     = oracleReadU16(body.data());
    out.protocolMinor     = oracleReadU16(&body[2]);
    out.prefixLength      = prefixLen;
    out.maxPayload        = oracleReadU16(&body[6]);
    out.capabilities      = oracleReadU32(&body[8]);
    out.bootloaderVersion = oracleReadU32(&body[12]);
    out.boardId           = oracleReadU32(&body[16]);
    std::memcpy(out.uid, &body[20], EMBR_BOOT_UID_SIZE);
    out.slotAddress    = oracleReadU32(&body[32]);
    out.slotSize       = oracleReadU32(&body[36]);
    out.stagingAddress = oracleReadU32(&body[40]);
    out.stagingSize    = oracleReadU32(&body[44]);
    out.state          = body[48];
    out.entryReason    = body[49];
    out.appStatus      = body[50];
    out.uploadStatus   = body[51];
    out.appVersion     = oracleReadU32(&body[52]);
    out.appHashPrefix  = oracleReadU32(&body[56]);
    out.optionBytes    = oracleReadU32(&body[60]);
    return true;
}

bool
oracleForEachTlv
(
    const std::vector<uint8_t> &body,
    std::vector<OracleTlv>     &tlvsOut
)
{
    tlvsOut.clear();
    if (body.size() < EMBR_BOOT_INFO_PREFIX_SIZE)
    {
        return false;
    }
    size_t pos = oracleReadU16(&body[4]);
    if (pos > body.size())
    {
        return false;
    }
    while (pos < body.size())
    {
        if ((body.size() - pos) < 2U)
        {
            return false;
        }
        const uint8_t type   = body[pos];
        const uint8_t tlvLen = body[pos + 1U];
        if ((body.size() - pos - 2U) < tlvLen)
        {
            return false;
        }
        OracleTlv item;
        item.type = type;
        if (tlvLen > 0U)
        {
            item.data.assign(&body[pos + 2U], &body[pos + 2U + tlvLen]);
        }
        tlvsOut.push_back(std::move(item));
        pos += 2U + static_cast<size_t>(tlvLen);
    }
    return true;
}

bool
equalBootInfoPrefix
(
    const embrBootInfo_t &a,
    const embrBootInfo_t &b
)
{
    return (a.protocolMajor == b.protocolMajor) &&
           (a.protocolMinor == b.protocolMinor) &&
           (a.prefixLength == b.prefixLength) &&
           (a.maxPayload == b.maxPayload) &&
           (a.capabilities == b.capabilities) &&
           (a.bootloaderVersion == b.bootloaderVersion) &&
           (a.boardId == b.boardId) &&
           (std::memcmp(a.uid, b.uid, EMBR_BOOT_UID_SIZE) == 0) &&
           (a.slotAddress == b.slotAddress) && (a.slotSize == b.slotSize) &&
           (a.stagingAddress == b.stagingAddress) &&
           (a.stagingSize == b.stagingSize) && (a.state == b.state) &&
           (a.entryReason == b.entryReason) && (a.appStatus == b.appStatus) &&
           (a.uploadStatus == b.uploadStatus) &&
           (a.appVersion == b.appVersion) &&
           (a.appHashPrefix == b.appHashPrefix) &&
           (a.optionBytes == b.optionBytes);
}

bool
equalBootloaderInfo
(
    const BootloaderInfo &a,
    const BootloaderInfo &b
)
{
    return equalBootInfoPrefix(a.prefix, b.prefix) &&
           (a.slotHeader == b.slotHeader) && (a.keyIds == b.keyIds) &&
           (a.crashCount == b.crashCount) && (a.lastFault == b.lastFault) &&
           (a.resetCause == b.resetCause);
}

void
testRawInfoAndTlvs
(
    const std::vector<uint8_t> &body
)
{
    embrBootInfo_t infoGot{};
    embrBootInfo_t infoWant{};
    const bool     bGot = embrBootInfoDecode(
        body.empty() ? nullptr : body.data(), body.size(), &infoGot
    );
    const bool bWant = oracleInfoDecode(body, infoWant);
    if (bGot != bWant)
    {
        std::abort();
    }
    if (bGot && !equalBootInfoPrefix(infoGot, infoWant))
    {
        std::abort();
    }

    struct TlvCapture
    {
        const uint8_t         *pBase = nullptr;
        size_t                 len   = 0U;
        std::vector<OracleTlv> tlvs;
    } cap{.pBase = body.data(), .len = body.size(), .tlvs = {}};

    const bool bTlvGot = embrBootInfoForEachTlv(
        body.empty() ? nullptr : body.data(), body.size(),
        [](uint8_t type, const uint8_t *pData, uint8_t len, void *pUser)
        {
            auto *pCap = static_cast<TlvCapture *>(pUser);
            if ((len > 0U) && ((pData < pCap->pBase) ||
                               (pData + len > pCap->pBase + pCap->len)))
            {
                std::abort();
            }
            OracleTlv tlv;
            tlv.type = type;
            if (len > 0U)
            {
                tlv.data.assign(pData, pData + len);
            }
            pCap->tlvs.push_back(std::move(tlv));
        },
        &cap
    );

    std::vector<OracleTlv> wantTlvs;
    const bool             bTlvWant = oracleForEachTlv(body, wantTlvs);
    if ((bTlvGot != bTlvWant) || (cap.tlvs.size() != wantTlvs.size()))
    {
        std::abort();
    }
    for (size_t i = 0U; i < cap.tlvs.size(); ++i)
    {
        if ((cap.tlvs[i].type != wantTlvs[i].type) ||
            (cap.tlvs[i].data != wantTlvs[i].data))
        {
            std::abort();
        }
    }
}

std::vector<uint8_t>
buildStructuredInfoPayload
(
    FuzzedDataProvider &fdp
)
{
    std::vector<uint8_t> payload;
    payload.push_back(EMBR_BOOT_OK);
    const auto prefixLen = fdp.ConsumeIntegralInRange<size_t>(
        EMBR_BOOT_INFO_PREFIX_SIZE, EMBR_BOOT_INFO_PREFIX_SIZE + 32U
    );
    const auto           prefixBytes = fdp.ConsumeBytes<uint8_t>(prefixLen);
    std::vector<uint8_t> prefix(prefixLen, 0U);
    if (!prefixBytes.empty())
    {
        std::memcpy(prefix.data(), prefixBytes.data(), prefixBytes.size());
    }
    prefix[4] = static_cast<uint8_t>(prefixLen & 0xFFU);
    prefix[5] = static_cast<uint8_t>(prefixLen >> 8U);
    payload.insert(payload.end(), prefix.begin(), prefix.end());

    const auto nTlvs = fdp.ConsumeIntegralInRange<size_t>(0U, 6U);
    for (size_t i = 0U; (i < nTlvs) && (payload.size() < 900U); ++i)
    {
        const auto type = fdp.ConsumeIntegralInRange<uint8_t>(1U, 6U);
        const auto len  = fdp.ConsumeIntegralInRange<uint8_t>(0U, 64U);
        const auto val  = fdp.ConsumeBytes<uint8_t>(len);
        payload.push_back(type);
        payload.push_back(static_cast<uint8_t>(val.size()));
        payload.insert(payload.end(), val.begin(), val.end());
    }
    return payload;
}

void
fuzzGetInfoReply
(
    FuzzedDataProvider &fdp
)
{
    std::vector<uint8_t> payload;
    if (fdp.ConsumeBool())
    {
        payload = buildStructuredInfoPayload(fdp);
    }
    else
    {
        const auto len =
            fdp.ConsumeIntegralInRange<size_t>(0U, EMBR_BOOT_MAX_PAYLOAD);
        payload = fdp.ConsumeBytes<uint8_t>(len);
    }

    const auto noiseLen = fdp.ConsumeIntegralInRange<size_t>(0U, 32U);
    const auto noise    = fdp.ConsumeBytes<uint8_t>(noiseLen);
    const bool bWrap    = fdp.ConsumeBool();
    const bool bTimeout = !bWrap && fdp.ConsumeBool();

    ClientOptions opts;
    opts.responseTimeout = std::chrono::milliseconds(1);
    opts.attempts        = 1;

    HostileReplyTransport transportA(payload, bWrap, noise, bTimeout);
    BootloaderClient      clientA(transportA, opts);

    bool           bOkReply = false;
    BootloaderInfo infoWithoutUnknown{};
    try
    {
        const auto r = clientA.getInfo();
        if (r.ok())
        {
            bOkReply           = true;
            infoWithoutUnknown = r.value;
        }
    }
    catch (const ResponseTimeout &e)
    {
        (void)e;
    }
    catch (const BadResponse &)
    {
        if (bWrap && !payload.empty() &&
            (payload[0] <= EMBR_BOOT_ERR_UNSAFE_POWER) &&
            (payload[0] == EMBR_BOOT_OK))
        {
            const std::vector<uint8_t> body(payload.begin() + 1, payload.end());
            embrBootInfo_t             tmp{};
            if (oracleInfoDecode(body, tmp))
            {
                std::abort();
            }
        }
    }
    catch (const TransportClosed &e)
    {
        (void)e;
    }
    catch (...)
    {
        std::abort();
    }

    if (!bOkReply || !bWrap)
    {
        return;
    }

    const std::vector<uint8_t> body(payload.begin() + 1, payload.end());
    std::vector<OracleTlv>     parsedTlvs;
    if (!oracleForEachTlv(body, parsedTlvs))
    {
        return;
    }

    std::vector<uint8_t> withUnknown = payload;
    const auto unkType = fdp.ConsumeIntegralInRange<uint8_t>(0x40U, 0xFEU);
    const auto unkLen  = fdp.ConsumeIntegralInRange<uint8_t>(0U, 16U);
    const auto unkVal  = fdp.ConsumeBytes<uint8_t>(unkLen);
    if ((withUnknown.size() + 2U + unkVal.size()) > EMBR_BOOT_MAX_PAYLOAD)
    {
        return;
    }
    withUnknown.push_back(unkType);
    withUnknown.push_back(static_cast<uint8_t>(unkVal.size()));
    withUnknown.insert(withUnknown.end(), unkVal.begin(), unkVal.end());

    HostileReplyTransport transportB(withUnknown, true, noise, false);
    BootloaderClient      clientB(transportB, opts);
    try
    {
        const auto r2 = clientB.getInfo();
        if (!r2.ok() || !equalBootloaderInfo(r2.value, infoWithoutUnknown))
        {
            std::abort();
        }
    }
    catch (...)
    {
        std::abort();
    }
}

void
fuzzStatusReply
(
    FuzzedDataProvider &fdp
)
{
    const auto len =
        fdp.ConsumeIntegralInRange<size_t>(0U, EMBR_BOOT_MAX_PAYLOAD);
    const auto payload = fdp.ConsumeBytes<uint8_t>(len);
    const bool bWrap   = fdp.ConsumeBool();

    ClientOptions opts;
    opts.responseTimeout = std::chrono::milliseconds(1);
    opts.attempts        = 1;

    HostileReplyTransport transport(payload, bWrap, {}, false);
    BootloaderClient      client(transport, opts);
    try
    {
        const auto st = client.status();
        if (st.ok())
        {
            if (!bWrap || (payload.size() < EMBR_BOOT_STATUS_RESPONSE_SIZE) ||
                (payload[1] > EMBR_BOOT_STATE_FINISHED) ||
                (payload[2] > EMBR_BOOT_OP_CONSENT) ||
                (payload[11] > EMBR_BOOT_ERR_UNSAFE_POWER))
            {
                std::abort();
            }
            if ((static_cast<uint8_t>(st.value.state) != payload[1]) ||
                (static_cast<uint8_t>(st.value.operation) != payload[2]) ||
                (st.value.done != oracleReadU32(&payload[3])) ||
                (st.value.total != oracleReadU32(&payload[7])) ||
                (static_cast<uint8_t>(st.value.lastError) != payload[11]))
            {
                std::abort();
            }
        }
    }
    catch (const ResponseTimeout &e)
    {
        (void)e;
    }
    catch (const BadResponse &)
    {
        if (bWrap && !payload.empty() && (payload[0] == EMBR_BOOT_OK) &&
            (payload.size() >= EMBR_BOOT_STATUS_RESPONSE_SIZE) &&
            (payload[1] <= EMBR_BOOT_STATE_FINISHED) &&
            (payload[2] <= EMBR_BOOT_OP_CONSENT) &&
            (payload[11] <= EMBR_BOOT_ERR_UNSAFE_POWER))
        {
            std::abort();
        }
    }
    catch (const TransportClosed &e)
    {
        (void)e;
    }
    catch (...)
    {
        std::abort();
    }
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput // NOLINT(readability-identifier-naming)
    (
        const uint8_t *pData,
        size_t         size
    )
{
    FuzzedDataProvider fdp(pData, size);

    {
        const auto bodyLen = fdp.ConsumeIntegralInRange<size_t>(0U, 256U);
        const auto body    = fdp.ConsumeBytes<uint8_t>(bodyLen);
        testRawInfoAndTlvs(body);
    }

    fuzzGetInfoReply(fdp);
    fuzzStatusReply(fdp);
    return 0;
}
