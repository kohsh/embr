/**
 * @file board.c
 * @brief The Raspberry Pi Pico 2 reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/reference/pico2/board.h>

/* ==== Private Variables =================================================== */

static embrBootSector_t sSectors[EMBR_REF_SECTOR_COUNT];
static bool             sBSectorsInit = false;

static embrBootLayout_t sLayout = {
    .pSectors            = sSectors,
    .sectorCount         = EMBR_REF_SECTOR_COUNT,
    .slotFirstSector     = EMBR_REF_SLOT_FIRST_SECTOR,
    .slotAddress         = EMBR_REF_SLOT_ADDRESS,
    .slotSize            = EMBR_REF_SLOT_SIZE,
    .stateAddress        = EMBR_REF_STATE_ADDRESS,
    .stateSectorIndex    = EMBR_REF_STATE_SECTOR_INDEX,
    .programGranuleBytes = 256U,
    .stateWordStride     = 256U,
    .bStrictEcc          = false,
    .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
    .ramStart            = EMBR_REF_RAM_START,
    .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
};

/* ==== Public Function Implementations ===================================== */

const embrBootLayout_t *
embrRefPico2BoardLayout
(
    embrBootArch_t arch
)
{
    if (!sBSectorsInit)
    {
        for (uint32_t i = 0U; i < EMBR_REF_SECTOR_COUNT; ++i)
        {
            sSectors[i].index   = i;
            sSectors[i].address = EMBR_REF_FLASH_BASE + (i * 4096UL);
            sSectors[i].size    = 4096UL;
        }
        sBSectorsInit = true;
    }
    sLayout.arch = arch;
    return &sLayout;
}
