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
#include <string.h>

/* ==== Private Function Implementations ==================================== */

static embrBootMailbox_t *
appMailbox
(
    const embrBootApp_t *pApp
)
{
    return pApp->cfg.pMailbox;
}

static uintptr_t
appStateBase
(
    const embrBootApp_t *pApp
)
{
    if (pApp->cfg.stateAddress != 0U)
    {
        return pApp->cfg.stateAddress;
    }
    return (uintptr_t)pApp->cfg.pSlot + EMBR_BOOT_SLOT_OFF_STATE;
}

static uint16_t
appStateStride
(
    const embrBootApp_t *pApp
)
{
    return (pApp->cfg.stateWordStride != 0U) ? pApp->cfg.stateWordStride : 4U;
}

static uint16_t
appGranuleBytes
(
    const embrBootApp_t *pApp
)
{
    uint16_t granule = (pApp->cfg.programGranuleBytes != 0U)
                           ? pApp->cfg.programGranuleBytes
                           : 4U;
    if (granule > 256U)
    {
        granule = 256U;
    }
    return granule;
}

static uintptr_t
appConfirmedAddress
(
    const embrBootApp_t *pApp
)
{
    return appStateBase(pApp) +
           (uintptr_t)embrBootSlotStateOffset(
               EMBR_BOOT_STATE_IDX_CONFIRMED, appStateStride(pApp)
           );
}

static bool
appReadBytes
(
    const embrBootApp_t *pApp,
    uintptr_t            address,
    uint8_t             *pOut,
    size_t               len
)
{
    const embrBootAppPort_t *pPort = pApp->cfg.pPort;
    if ((pPort != NULL) && (pPort->pfnRead != NULL))
    {
        return pPort->pfnRead(pPort->pCtx, address, pOut, len);
    }
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    const volatile uint8_t *pSrc = (const volatile uint8_t *)address;
    for (size_t i = 0U; i < len; ++i)
    {
        pOut[i] = pSrc[i];
    }
    return true;
}

static uint32_t
appReadU32Le
(
    const uint8_t bytes[4]
)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) |
           ((uint32_t)bytes[2] << 16U) | ((uint32_t)bytes[3] << 24U);
}

static void
appWriteU32Le
(
    uint8_t  bytes[4],
    uint32_t value
)
{
    bytes[0] = (uint8_t)(value & 0xFFU);
    bytes[1] = (uint8_t)((value >> 8U) & 0xFFU);
    bytes[2] = (uint8_t)((value >> 16U) & 0xFFU);
    bytes[3] = (uint8_t)((value >> 24U) & 0xFFU);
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
    if ((pApp == NULL) || (pCfg == NULL))
    {
        return false;
    }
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
    if ((pPort == NULL) || (pPort->pfnVectorTable == NULL) ||
        (pPort->pfnVectorTable(pPort->pCtx) != body) ||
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
    if (pApp->managed && (pApp->cfg.pPort->pfnWatchdogKick != NULL))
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
    uint8_t bytes[4];
    if (!appReadBytes(pApp, appConfirmedAddress(pApp), bytes, sizeof bytes))
    {
        return false;
    }
    /* A torn CONFIRMED counts as set: the app only writes it once healthy. */
    return appReadU32Le(bytes) != EMBR_BOOT_SLOT_WORD_ERASED;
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
    const embrBootAppPort_t *pPort = pApp->cfg.pPort;
    if (!embrBootAppIsConfirmed(pApp))
    {
        if (pPort->pfnProgram == NULL)
        {
            return false;
        }
        const uint16_t granule = appGranuleBytes(pApp);
        uint8_t        buf[256];
        (void)memset(buf, 0xFF, granule);
        appWriteU32Le(buf, EMBR_BOOT_SLOT_SET_CONFIRMED);
        if (!pPort->pfnProgram(
                pPort->pCtx, appConfirmedAddress(pApp), buf, granule
            ))
        {
            return false;
        }
    }
    if ((pPort->pfnOnConfirm != NULL) && !pPort->pfnOnConfirm(pPort->pCtx))
    {
        return false;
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
    if ((pApp->cfg.pPort != NULL) && (pApp->cfg.pPort->pfnReset != NULL))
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
    if (pApp->cfg.pPort->pfnReset != NULL)
    {
        pApp->cfg.pPort->pfnReset(pApp->cfg.pPort->pCtx);
    }
}
