/**
 * @file board.c
 * @brief The Raspberry Pi Pico 2 reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/reference/pico2/board.h>

/* The flash map, checked at compile time: the slot lies in flash, below it
 * the info block, and the app starts one 512-byte header sector into it. */
_Static_assert(
    EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE <=
        EMBR_REF_FLASH_BASE + EMBR_REF_FLASH_SIZE,
    "the update slot ends past the flash"
);
_Static_assert(
    EMBR_REF_APP_LOAD_ADDRESS == EMBR_REF_SLOT_ADDRESS + 0x200UL,
    "the app must start one 512-byte header sector into the slot"
);
_Static_assert(
    EMBR_REF_INFO_BLOCK_ADDRESS < EMBR_REF_SLOT_ADDRESS,
    "the bootloader info block must lie below the slot"
);
_Static_assert(
    EMBR_REF_MAILBOX_ADDRESS >= EMBR_REF_RAM_START,
    "the reboot mailbox must lie in RAM"
);
_Static_assert(
    EMBR_REF_MAILBOX_ADDRESS + 64UL <= EMBR_REF_RAM_START + EMBR_REF_RAM_SIZE,
    "the reboot mailbox must lie in RAM"
);
_Static_assert(
    EMBR_REF_STATE_ADDRESS ==
        EMBR_REF_FLASH_BASE + (EMBR_REF_STATE_SECTOR_INDEX * 4096UL),
    "the state sector's index and address disagree"
);
_Static_assert(
    EMBR_REF_SLOT_ADDRESS ==
        EMBR_REF_FLASH_BASE + (EMBR_REF_SLOT_FIRST_SECTOR * 4096UL),
    "the slot must start at its first 4 KB sector"
);
_Static_assert(
    EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE ==
        EMBR_REF_FLASH_BASE + (EMBR_REF_SECTOR_COUNT * 4096UL),
    "the slot must run to the end of the flash"
);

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
