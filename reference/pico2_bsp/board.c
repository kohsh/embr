/**
 * @file board.c
 * @ingroup embr_reference_pico2_board
 * @brief The Raspberry Pi Pico 2 reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/reference/common/flash_map.h>
#include <embr/reference/pico2/board.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>

/* The flash map, checked at compile time: a dedicated state sector, then the
 * slot from its first 4 KB sector to the end of the flash. */
EMBR_REF_CHECK_FLASH_MAP();
EMBR_REF_CHECK_MAILBOX();
EMBR_REF_CHECK_SECTOR_AT(
    EMBR_REF_STATE_ADDRESS,
    EMBR_REF_STATE_SECTOR_INDEX,
    EMBR_REF_SECTOR_SIZE,
    "the state sector's index and address disagree"
);
EMBR_REF_CHECK_SECTOR_AT(
    EMBR_REF_SLOT_ADDRESS,
    EMBR_REF_SLOT_FIRST_SECTOR,
    EMBR_REF_SECTOR_SIZE,
    "the slot must start at its first 4 KB sector"
);
EMBR_REF_CHECK_SECTOR_AT(
    EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE,
    EMBR_REF_SECTOR_COUNT,
    EMBR_REF_SECTOR_SIZE,
    "the slot must run to the end of the flash"
);

/* ==== Private Variables =================================================== */

/* The flash's sectors, filled on first use: 1024 of 4 KB. */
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
        embrRefFillSectors(
            sSectors, EMBR_REF_SECTOR_COUNT, 0U, EMBR_REF_FLASH_BASE,
            EMBR_REF_SECTOR_SIZE
        );
        sBSectorsInit = true;
    }
    sLayout.arch = arch;
    return &sLayout;
}
