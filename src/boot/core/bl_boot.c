/**
 * @file bl_boot.c
 * @brief The fast-path boot decision.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/core/bl_boot.h>
#include <embr/boot/core/bl_slot.h>

/* ==== Private Function Implementations ==================================== */

static void
bootEnterUpdateMode
(
    embrBootBootResult_t *pResult,
    embrBootEntryReason_t reason,
    uint32_t              appStatus
)
{
    pResult->action    = EMBR_BOOT_BOOT_UPDATE_MODE;
    pResult->reason    = reason;
    pResult->appStatus = (uint8_t)appStatus;
}

/** @brief The app's vector/entry table makes sense for the target architecture. */
static bool
bootVectorsValid
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    uint32_t                bodySize,
    embrBootBootResult_t   *pResult
)
{
    const embrBootLayout_t *pLayout = pConfig->pLayout;
    const uint32_t          body    = embrBootBodyAddress(pConfig);

    if (pLayout->arch == EMBR_BOOT_ARCH_RISCV)
    {
        if (bodySize < 4U)
        {
            return false;
        }
        pResult->stackPointer = 0U;
        pResult->entry        = body;
        return true;
    }

    if (pLayout->arch == EMBR_BOOT_ARCH_XTENSA)
    {
        uint8_t hdr[24];
        if (bodySize < sizeof hdr)
        {
            return false;
        }
        pHal->flashRead(pHal->pCtx, body, hdr, sizeof hdr);
        if (hdr[0] != 0xE9U)
        {
            return false;
        }
        pResult->stackPointer = 0U;
        pResult->entry        = body;
        return true;
    }

    uint8_t vectors[8];
    if (bodySize < sizeof vectors)
    {
        return false;
    }
    pHal->flashRead(pHal->pCtx, body, vectors, sizeof vectors);
    const uint32_t sp           = embrBootImageReadU32(&vectors[0]);
    const uint32_t entry        = embrBootImageReadU32(&vectors[4]);
    const uint32_t entryAddress = entry & ~1UL;

    if ((sp <= pLayout->ramStart) || (sp > pLayout->mailboxAddress) ||
        ((sp & 7U) != 0U) || ((entry & 1U) == 0U) || (entryAddress < body) ||
        (entryAddress >= (body + bodySize)))
    {
        return false;
    }
    pResult->stackPointer = sp;
    pResult->entry        = entry;
    return true;
}

static bool
bootSolidifyMagic
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig
)
{
    const embrBootLayout_t *pLayout = pConfig->pLayout;
    if (pLayout->bStrictEcc)
    {
        return true;
    }
    const uint16_t granule = (pLayout->programGranuleBytes != 0U)
                                 ? pLayout->programGranuleBytes
                                 : 4U;
    uint8_t        buf[256];
    pHal->flashRead(pHal->pCtx, pLayout->slotAddress, buf, granule);
    embrBootImageWriteU32(buf, EMBR_BOOT_IMAGE_MAGIC);
    if (!pHal->flashProgram(pHal->pCtx, pLayout->slotAddress, buf, granule))
    {
        return false;
    }
    uint8_t check[4];
    pHal->flashRead(pHal->pCtx, pLayout->slotAddress, check, sizeof check);
    return embrBootImageReadU32(check) == EMBR_BOOT_IMAGE_MAGIC;
}

/* ==== Public Function Implementations ===================================== */

void
embrBootMailboxOnReset
(
    embrBootMailbox_t *pMailbox,
    uint32_t           resetCause
)
{
    if (((resetCause & EMBR_BOOT_RESET_POWER) != 0U) ||
        !embrBootMailboxIsValid(pMailbox))
    {
        embrBootMailboxReset(pMailbox);
    }
    if ((pMailbox->inBootloader != 0U) &&
        ((resetCause & EMBR_BOOT_RESET_WATCHDOG) != 0U))
    {
        pMailbox->bootloaderResets++;
    }
    pMailbox->resetCause = resetCause;
    embrBootMailboxSeal(pMailbox);
}

bool
embrBootButtonHeld
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig
)
{
    if (!pHal->buttonDown(pHal->pCtx))
    {
        return false;
    }
    const uint32_t start = pHal->nowMs(pHal->pCtx);
    while ((pHal->nowMs(pHal->pCtx) - start) < pConfig->buttonHoldMs)
    {
        pHal->watchdogKick(pHal->pCtx);
        if (!pHal->buttonDown(pHal->pCtx))
        {
            return false;
        }
    }
    return true;
}

void
embrBootBoot
(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootMailbox_t      *pMailbox,
    bool                    bButtonHeld,
    embrBootBootResult_t   *pResult
)
{
    *pResult        = (embrBootBootResult_t){0};
    pResult->action = EMBR_BOOT_BOOT_UPDATE_MODE;

    /* A crash of the app that ran before this reset: a watchdog reset or a
     * lockup outside the bootloader, or a fault the app's handler recorded. */
    const bool bAppCrashed =
        ((pMailbox->inBootloader == 0U) &&
         (((pMailbox->resetCause &
            (EMBR_BOOT_RESET_WATCHDOG | EMBR_BOOT_RESET_LOCKUP)) != 0U) ||
          (pMailbox->faultRecorded != 0U))) != 0;
    pMailbox->faultRecorded = 0U;

    embrBootSlot_t slot;
    embrBootSlotRead(pHal, pConfig, &slot);
    pResult->trialsUsed = slot.trialsUsed;

    const uint32_t bodySize =
        embrBootImageReadU32(&slot.header[EMBR_BOOT_IMAGE_OFF_BODY_SIZE]);
    if (!slot.bMagic)
    {
        if (slot.uploadOpen == EMBR_BOOT_SLOT_WORD_SET)
        {
            bootEnterUpdateMode(
                pResult, EMBR_BOOT_REASON_UNFINISHED, EMBR_BOOT_APP_UNFINISHED
            );
        }
        else
        {
            bootEnterUpdateMode(
                pResult, EMBR_BOOT_REASON_NO_APP, EMBR_BOOT_APP_NONE
            );
        }
    }
    else if ((slot.verdict != EMBR_BOOT_IMAGE_HEADER_OK) ||
             !embrBootSlotBodyCrcMatches(pHal, pConfig, slot.header) ||
             !bootVectorsValid(pHal, pConfig, bodySize, pResult))
    {
        bootEnterUpdateMode(
            pResult, EMBR_BOOT_REASON_CORRUPT, EMBR_BOOT_APP_CORRUPT
        );
    }
    else
    {
        pResult->bAppValid = true;
        /* A torn CONFIRMED counts as set: the app only writes it once healthy. */
        pResult->bAppConfirmed = slot.confirmed != EMBR_BOOT_SLOT_WORD_UNSET;
        if (pResult->bAppConfirmed)
        {
            pResult->appStatus = (uint8_t)EMBR_BOOT_APP_CONFIRMED;
        }
        else
        {
            pResult->appStatus = (uint8_t)((uint32_t)EMBR_BOOT_APP_UNCONFIRMED |
                                           ((uint32_t)slot.trialsUsed << 4U));
        }
    }

    if (pResult->bAppConfirmed && bAppCrashed)
    {
        pMailbox->crashCount++;
    }

    /* Requests and the button take precedence over starting the app. */
    if ((pMailbox->requests & EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER) != 0U)
    {
        pMailbox->requests &= ~EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER;
        pResult->action     = EMBR_BOOT_BOOT_UPDATE_MODE;
        pResult->reason     = EMBR_BOOT_REASON_REQUESTED;
    }
    else if (bButtonHeld)
    {
        pResult->action = EMBR_BOOT_BOOT_UPDATE_MODE;
        pResult->reason = EMBR_BOOT_REASON_BUTTON;
    }
    else if (!pResult->bAppValid)
    {
        /* The reason was set above. */
    }
    else if (pResult->bAppConfirmed)
    {
        if (!pConfig->pLayout->bStrictEcc &&
            (slot.confirmed == EMBR_BOOT_SLOT_WORD_TORN))
        {
            (void)embrBootSlotProgramState(
                pHal, pConfig, EMBR_BOOT_STATE_IDX_CONFIRMED,
                EMBR_BOOT_SLOT_SET_CONFIRMED
            );
        }
        if (pMailbox->crashCount >= EMBR_BOOT_MAILBOX_CRASH_LIMIT)
        {
            bootEnterUpdateMode(
                pResult, EMBR_BOOT_REASON_CRASH_LOOP, EMBR_BOOT_APP_CRASH_LOOP
            );
        }
        else
        {
            pResult->action = EMBR_BOOT_BOOT_JUMP;
        }
    }
    else if (slot.trialsUsed >= EMBR_BOOT_SLOT_TRIALS)
    {
        bootEnterUpdateMode(
            pResult, EMBR_BOOT_REASON_FAILED_TRIALS,
            (uint32_t)EMBR_BOOT_APP_FAILED_TRIALS |
                (EMBR_BOOT_SLOT_TRIALS << 4U)
        );
    }
    else
    {
        /* Solidify the magic (on non-ECC flash), then burn the next trial
         * before running the app. */
        const bool bProgrammed =
            (bootSolidifyMagic(pHal, pConfig) &&
             embrBootSlotProgramState(
                 pHal, pConfig,
                 (embrBootStateIndex_t)(EMBR_BOOT_STATE_IDX_TRIAL0 +
                                        slot.trialsUsed),
                 EMBR_BOOT_SLOT_SET_TRIAL + slot.trialsUsed
             )) != 0;
        if (bProgrammed)
        {
            pResult->trialsUsed = (uint8_t)(slot.trialsUsed + 1U);
            pResult->action     = EMBR_BOOT_BOOT_JUMP;
        }
        else
        {
            bootEnterUpdateMode(
                pResult, EMBR_BOOT_REASON_CORRUPT, EMBR_BOOT_APP_CORRUPT
            );
        }
    }

    if (pResult->action == EMBR_BOOT_BOOT_JUMP)
    {
        pResult->reason        = EMBR_BOOT_REASON_NONE;
        pMailbox->inBootloader = 0U;
    }
    else
    {
        pMailbox->inBootloader    = 1U;
        pMailbox->lastEntryReason = (uint32_t)pResult->reason;
    }
    embrBootMailboxSeal(pMailbox);
}
