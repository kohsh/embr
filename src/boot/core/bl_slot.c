/**
 * @file bl_slot.c
 * @brief Reading the app slot, its checks, and strided state-word programming.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/core/bl_slot.h>

/* ==== Library Includes ==================================================== */

#include <embr/boot/image/image_crypto.h>

/* ==== Standard Library Includes =========================================== */

#include <string.h>

/* ==== Private Function Implementations ==================================== */

static uint16_t
slotStateStride
(
    const embrBootLayout_t *pLayout
)
{
    return (pLayout->stateWordStride != 0U) ? pLayout->stateWordStride : 4U;
}

static uint16_t
slotGranuleBytes
(
    const embrBootLayout_t *pLayout
)
{
    uint16_t granule = (pLayout->programGranuleBytes != 0U)
                           ? pLayout->programGranuleBytes
                           : 4U;
    if (granule > 256U)
    {
        granule = 256U;
    }
    return granule;
}

/* ==== Public Function Implementations ===================================== */

void
embrBootConfigDefaults
(
    embrBootConfig_t       *pConfig,
    const embrBootLayout_t *pLayout
)
{
    *pConfig               = (embrBootConfig_t){0};
    pConfig->pLayout       = pLayout;
    pConfig->capabilities  = EMBR_BOOT_CAP_ED25519 | EMBR_BOOT_CAP_RESUME |
                             EMBR_BOOT_CAP_CONSENT | EMBR_BOOT_CAP_CRASH_REPORT;
    pConfig->bRequireBor   = true;
    pConfig->buttonHoldMs  = 1000U;
    pConfig->idleTimeoutMs = 30000U;
    pConfig->consentTimeoutMs = 60000U;
#ifdef EMBR_BOOT_WAKE_HEADER_ONLY
    pConfig->bWakeHeaderOnly = true;
#endif
}

uint32_t
embrBootBodyAddress
(
    const embrBootConfig_t *pConfig
)
{
    return pConfig->pLayout->slotAddress + EMBR_BOOT_SLOT_OFF_BODY;
}

uint32_t
embrBootMaxBodySize
(
    const embrBootConfig_t *pConfig
)
{
    return pConfig->pLayout->slotSize - EMBR_BOOT_SLOT_OFF_BODY;
}

embrBootImageLimits_t
embrBootLimits
(
    const embrBootConfig_t *pConfig
)
{
    const embrBootImageLimits_t limits = {
        .boardId       = pConfig->boardId,
        .loadAddress   = embrBootBodyAddress(pConfig),
        .maxBodySize   = embrBootMaxBodySize(pConfig),
        .protocolMinor = EMBR_BOOT_PROTOCOL_MINOR,
    };
    return limits;
}

uint32_t
embrBootSlotStateAddress
(
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx
)
{
    const embrBootLayout_t *pLayout = pConfig->pLayout;
    return pLayout->stateAddress +
           embrBootSlotStateOffset(
               (uint32_t)stateIdx, slotStateStride(pLayout)
           );
}

uint32_t
embrBootSlotReadState
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx
)
{
    uint8_t bytes[4];
    pHal->flashRead(
        pHal->pCtx, embrBootSlotStateAddress(pConfig, stateIdx), bytes,
        sizeof bytes
    );
    return embrBootImageReadU32(bytes);
}

void
embrBootSlotRead
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootSlot_t         *pSlot
)
{
    pHal->flashRead(
        pHal->pCtx, pConfig->pLayout->slotAddress, pSlot->header,
        EMBR_BOOT_IMAGE_HEADER_SIZE
    );
    pSlot->bMagic =
        embrBootImageReadU32(&pSlot->header[EMBR_BOOT_IMAGE_OFF_MAGIC]) ==
        EMBR_BOOT_IMAGE_MAGIC;
    const embrBootImageLimits_t limits = embrBootLimits(pConfig);
    pSlot->verdict = embrBootImageHeaderCheck(pSlot->header, &limits, false);

    pSlot->uploadOpen = embrBootSlotClassify(
        embrBootSlotReadState(pHal, pConfig, EMBR_BOOT_STATE_IDX_UPLOAD_OPEN),
        EMBR_BOOT_SLOT_SET_UPLOAD_OPEN
    );
    pSlot->consented = embrBootSlotClassify(
        embrBootSlotReadState(pHal, pConfig, EMBR_BOOT_STATE_IDX_CONSENTED),
        EMBR_BOOT_SLOT_SET_CONSENTED
    );
    pSlot->confirmed = embrBootSlotClassify(
        embrBootSlotReadState(pHal, pConfig, EMBR_BOOT_STATE_IDX_CONFIRMED),
        EMBR_BOOT_SLOT_SET_CONFIRMED
    );
    pSlot->trialsUsed = 0U;
    for (uint32_t i = 0U; i < EMBR_BOOT_SLOT_TRIALS; ++i)
    {
        if (embrBootSlotReadState(
                pHal, pConfig,
                (embrBootStateIndex_t)(EMBR_BOOT_STATE_IDX_TRIAL0 + i)
            ) != EMBR_BOOT_SLOT_WORD_ERASED)
        {
            pSlot->trialsUsed++;
        }
    }
}

bool
embrBootSlotProgramState
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx,
    uint32_t                value
)
{
    const embrBootLayout_t *pLayout = pConfig->pLayout;
    const uint32_t          addr = embrBootSlotStateAddress(pConfig, stateIdx);
    /* The word's own bytes only: never over the next word (slot_layout.h). */
    const uint16_t len = embrBootSlotStateProgramBytes(
        slotGranuleBytes(pLayout), slotStateStride(pLayout)
    );

    if (pLayout->bStrictEcc)
    {
        uint8_t existing[256];
        pHal->flashRead(pHal->pCtx, addr, existing, len);
        if (embrBootImageReadU32(existing) == value)
        {
            return true;
        }
        for (uint16_t i = 0U; i < len; ++i)
        {
            if (existing[i] != 0xFFU)
            {
                return false;
            }
        }
    }

    uint8_t buf[256];
    (void)memset(buf, 0xFF, len);
    embrBootImageWriteU32(buf, value);
    if (!pHal->flashProgram(pHal->pCtx, addr, buf, len))
    {
        return false;
    }
    return embrBootSlotReadState(pHal, pConfig, stateIdx) == value;
}

bool
embrBootSlotBodyCrcMatches
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    const uint8_t           header[EMBR_BOOT_IMAGE_HEADER_SIZE]
)
{
    const uint32_t bodySize =
        embrBootImageReadU32(&header[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]);
    const uint32_t expected =
        embrBootImageReadU32(&header[EMBR_BOOT_IMAGE_OFF_BODY_CRC]);
    return pHal->flashCrc(pHal->pCtx, embrBootBodyAddress(pConfig), bodySize) ==
           expected;
}

int
embrBootSignaturePolicy
(
    const embrBootConfig_t *pConfig,
    const uint8_t           header[EMBR_BOOT_IMAGE_HEADER_SIZE]
)
{
    if (embrBootImageReadU16(&header[EMBR_BOOT_IMAGE_OFF_SIGNATURE_SCHEME]) !=
        EMBR_BOOT_IMAGE_SIG_ED25519)
    {
        return 1;
    }
    const uint8_t keyId = header[EMBR_BOOT_IMAGE_OFF_KEY_ID];
    for (uint8_t i = 0U; (i < pConfig->keyCount) && (i < EMBR_BOOT_MAX_KEYS);
         ++i)
    {
        if (pConfig->keyIds[i] == keyId)
        {
            return embrBootImageSignatureCheck(header, pConfig->publicKeys[i])
                       ? 0
                       : -1;
        }
    }
    return 1;
}
