/**
 * @file board.c
 * @ingroup embr_reference_weact_g474_board
 * @brief The STM32G474CE reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/contract/slot_layout.h>
#include <embr/reference/common/flash_map.h>
#include <embr/reference/weact_g474/board.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>

/* The flash map, checked at compile time: the slot is whole 2 KB pages. */
EMBR_REF_CHECK_FLASH_MAP();
EMBR_REF_CHECK_MAILBOX();
EMBR_REF_CHECK_SECTOR_AT(
    EMBR_REF_SLOT_ADDRESS,
    EMBR_REF_SLOT_FIRST_SECTOR,
    EMBR_REF_SECTOR_SIZE,
    "the slot must start at its first 2 KB page"
);
_Static_assert(
    (EMBR_REF_SLOT_SIZE % EMBR_REF_SECTOR_SIZE) == 0U,
    "the slot must be whole 2 KB pages"
);

/* ==== Private Variables =================================================== */

/* The G474's pages, filled on first use: 256 of 2 KB. */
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
embrRefWeActG474BoardLayout
(
    void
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
    return &kLayout;
}
