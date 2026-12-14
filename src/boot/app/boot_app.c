/**
 * @file boot_app.c
 * @ingroup embr_boot_app
 * @brief The app's side of the boot contract.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/app/boot_app.h>
#include <embr/boot/contract/slot_layout.h>

/* ==== Standard Library Includes =========================================== */

#include <stddef.h>

/* ==== Private Function Implementations ==================================== */

static embrBootMailbox_t *
appMailbox
(
    const embrBootApp_t *pApp
)
{
    return pApp->cfg.pMailbox;
}

static uint32_t
appSlotWord
(
    const embrBootApp_t *pApp,
    uint32_t             offset
)
{
    const uint8_t *pSlot = (const uint8_t *)pApp->cfg.pSlot;
    return *(const volatile uint32_t *)(const void *)(pSlot + offset);
}

/** @brief Makes the mailbox valid (an empty one if it wasn't) for a change. */
static embrBootMailbox_t *
appMailboxOpen
(
    const embrBootApp_t *pApp
)
{
    embrBootMailbox_t *pMailbox = appMailbox(pApp);
    if (!embrBootMailboxIsValid(pMailbox))
    {
        embrBootMailboxReset(pMailbox);
    }
    return pMailbox;
}

/* ==== Public Function Implementations ===================================== */

bool
embrBootAppInit
(
    embrBootApp_t             *pApp,
    const embrBootAppConfig_t *pCfg
)
{
    pApp->cfg        = *pCfg;
    pApp->managed    = false;
    pApp->resetCause = 0U;
    for (uint32_t i = 0U; i < EMBR_BOOT_APP_MAX_TASKS; ++i)
    {
        pApp->checkedIn[i] = 0U;
    }
    if (pApp->cfg.taskCount > EMBR_BOOT_APP_MAX_TASKS)
    {
        pApp->cfg.taskCount = EMBR_BOOT_APP_MAX_TASKS;
    }

    const embrBootAppPort_t *pPort = pCfg->pPort;
    const uintptr_t body = (uintptr_t)pCfg->pSlot + EMBR_BOOT_SLOT_OFF_BODY;
    if ((pPort == NULL) || (pPort->pfnVectorTable(pPort->pCtx) != body) ||
        !embrBootInfoBlockIsValid(pCfg->pInfoBlock))
    {
        return false;
    }

    pApp->managed                     = true;
    const embrBootMailbox_t *pMailbox = appMailbox(pApp);
    if (embrBootMailboxIsValid(pMailbox))
    {
        pApp->resetCause = pMailbox->resetCause;
    }
    return true;
}

bool
embrBootAppIsManaged
(
    const embrBootApp_t *pApp
)
{
    return pApp->managed;
}

uint32_t
embrBootAppResetCause
(
    const embrBootApp_t *pApp
)
{
    return pApp->resetCause;
}

const embrBootInfoBlock_t *
embrBootAppInfo
(
    const embrBootApp_t *pApp
)
{
    if (!pApp->managed)
    {
        return NULL;
    }
    return pApp->cfg.pInfoBlock;
}

void
embrBootAppCheckIn
(
    embrBootApp_t *pApp,
    uint32_t       task
)
{
    if (task < pApp->cfg.taskCount)
    {
        pApp->checkedIn[task] = 1U;
    }
}

bool
embrBootAppService
(
    embrBootApp_t *pApp
)
{
    for (uint32_t i = 0U; i < pApp->cfg.taskCount; ++i)
    {
        if (pApp->checkedIn[i] == 0U)
        {
            return false;
        }
    }
    for (uint32_t i = 0U; i < pApp->cfg.taskCount; ++i)
    {
        pApp->checkedIn[i] = 0U;
    }
    if (pApp->managed)
    {
        pApp->cfg.pPort->pfnWatchdogKick(pApp->cfg.pPort->pCtx);
    }
    return true;
}

bool
embrBootAppIsConfirmed
(
    const embrBootApp_t *pApp
)
{
    if (!pApp->managed)
    {
        return false;
    }
    return appSlotWord(pApp, EMBR_BOOT_SLOT_OFF_CONFIRMED) ==
           EMBR_BOOT_SLOT_SET_CONFIRMED;
}

bool
embrBootAppConfirm
(
    embrBootApp_t *pApp
)
{
    if (!pApp->managed)
    {
        return false;
    }
    if (!embrBootAppIsConfirmed(pApp))
    {
        const embrBootAppPort_t *pPort = pApp->cfg.pPort;
        (void)pPort->pfnProgramWord(
            pPort->pCtx,
            (uintptr_t)pApp->cfg.pSlot + EMBR_BOOT_SLOT_OFF_CONFIRMED,
            EMBR_BOOT_SLOT_SET_CONFIRMED
        );
    }
    embrBootMailbox_t *pMailbox = appMailboxOpen(pApp);
    pMailbox->requests &= ~EMBR_BOOT_MAILBOX_REQ_FIRST_BOOT_AFTER_UPDATE;
    embrBootMailboxSeal(pMailbox);
    return embrBootAppIsConfirmed(pApp);
}

void
embrBootAppClearCrashes
(
    embrBootApp_t *pApp
)
{
    if (!pApp->managed)
    {
        return;
    }
    embrBootMailbox_t *pMailbox = appMailboxOpen(pApp);
    pMailbox->crashCount        = 0U;
    embrBootMailboxSeal(pMailbox);
}

void
embrBootAppFaultReset
(
    embrBootApp_t *pApp,
    uint32_t       fault
)
{
    if (pApp->managed)
    {
        embrBootMailbox_t *pMailbox = appMailboxOpen(pApp);
        pMailbox->faultRecorded     = 1U;
        pMailbox->lastFault         = fault;
        embrBootMailboxSeal(pMailbox);
    }
    if (pApp->cfg.pPort != NULL)
    {
        pApp->cfg.pPort->pfnReset(pApp->cfg.pPort->pCtx);
    }
}

void
embrBootAppEnterBootloader
(
    embrBootApp_t *pApp
)
{
    if (!pApp->managed)
    {
        return;
    }
    embrBootMailbox_t *pMailbox  = appMailboxOpen(pApp);
    pMailbox->requests          |= EMBR_BOOT_MAILBOX_REQ_ENTER_BOOTLOADER;
    embrBootMailboxSeal(pMailbox);
    pApp->cfg.pPort->pfnReset(pApp->cfg.pPort->pCtx);
}
