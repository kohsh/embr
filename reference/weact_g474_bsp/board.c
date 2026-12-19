/**
 * @file board.c
 * @brief The WeAct STM32G474CE reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/contract/slot_layout.h>
#include <embr/reference/weact_g474/board.h>

/* ==== Private Variables =================================================== */

static embrBootSector_t sSectors[EMBR_REF_SECTOR_COUNT];
static bool             sBSectorsInit = false;

static const embrBootLayout_t kLayout = {
    .pSectors            = sSectors,
    .sectorCount         = EMBR_REF_SECTOR_COUNT,
    .slotFirstSector     = EMBR_REF_SLOT_FIRST_SECTOR,
    .slotAddress         = EMBR_REF_SLOT_ADDRESS,
    .slotSize            = EMBR_REF_SLOT_SIZE,
    .stateAddress        = EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_SLOT_OFF_STATE,
    .stateSectorIndex    = UINT32_MAX,
    .programGranuleBytes = 8U,
    .stateWordStride     = 8U,
    .bStrictEcc          = true,
    .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
    .ramStart            = EMBR_REF_RAM_START,
    .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
};

/* ==== Public Function Implementations ===================================== */

const embrBootLayout_t *
embrRefG4BoardLayout
(
    void
)
{
    if (!sBSectorsInit)
    {
        for (uint32_t i = 0U; i < EMBR_REF_SECTOR_COUNT; ++i)
        {
            sSectors[i].index   = i;
            sSectors[i].address = EMBR_REF_FLASH_BASE + (i * 2048UL);
            sSectors[i].size    = 2048UL;
        }
        sBSectorsInit = true;
    }
    return &kLayout;
}
