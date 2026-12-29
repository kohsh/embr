/**
 * @file board.c
 * @ingroup embr_reference_esp_board
 * @brief The ESP reference boards' Embr Boot layout.
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/common/flash_map.h>
#include <embr/reference/esp/board.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* The flash map, checked at compile time, and what ESP-IDF's partition table
 * and flash MMU need of it: 64 KB-aligned apps, whole 4 KB sectors. */
EMBR_REF_CHECK_FLASH_MAP();
EMBR_REF_CHECK_SECTOR_AT(
    EMBR_REF_STATE_ADDRESS,
    EMBR_REF_STATE_SECTOR_INDEX,
    EMBR_REF_SECTOR_SIZE,
    "the state sector's index and address disagree"
);
_Static_assert(
    (EMBR_REF_APP_LOAD_ADDRESS % 0x10000UL) == 0U,
    "the app (ota_0) must be 64 KB-aligned for the flash MMU"
);
_Static_assert(
    (EMBR_REF_FACTORY_ADDRESS % 0x10000UL) == 0U,
    "the factory app must be 64 KB-aligned"
);
_Static_assert(
    ((EMBR_REF_INFO_BLOCK_ADDRESS | EMBR_REF_STATE_ADDRESS) %
     EMBR_REF_SECTOR_SIZE) == 0U,
    "the info block and state sector must be whole 4 KB sectors"
);
_Static_assert(
    EMBR_REF_STATE_ADDRESS < EMBR_REF_FACTORY_ADDRESS,
    "the state sector must lie below the factory app"
);
_Static_assert(
    ((EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE + EMBR_REF_SECTOR_SIZE - 1UL) /
     EMBR_REF_SECTOR_SIZE) -
            (EMBR_REF_SLOT_ADDRESS / EMBR_REF_SECTOR_SIZE) ==
        EMBR_REF_SLOT_SECTOR_COUNT,
    "the slot's sector count and extent disagree"
);

/* ==== Private Macros ====================================================== */

/**
 * @brief What Embr Boot programs at once: the SPI NOR flash's 256-byte page.
 *        A state word is still programmed with its own 4 bytes (stride 4).
 *        With 4, an update took 64 times the flash operations, each of which
 *        parks the other core.
 */
enum
{
    RefProgramGranule = 256,
};

_Static_assert(
    (EMBR_REF_SLOT_ADDRESS % RefProgramGranule) == 0U,
    "the slot's header is programmed in whole granules: align the slot to one"
);

/** @brief The erase sector the slot starts in (its header shares it). */
#define REF_SLOT_FIRST_ADDRESS                                                 \
    (EMBR_REF_SLOT_ADDRESS & ~(EMBR_REF_SECTOR_SIZE - 1UL))

/* ==== Private Variables =================================================== */

static embrBootSector_t sSectors[EMBR_REF_SECTOR_COUNT];
static bool             sBSectorsInit = false;

static const embrBootLayout_t kLayout = {
    .pSectors            = sSectors,
    .sectorCount         = EMBR_REF_SECTOR_COUNT,
    .slotFirstSector     = EMBR_REF_SLOT_FIRST_SECTOR,
    .slotAddress         = EMBR_REF_SLOT_ADDRESS,
    .slotSize            = EMBR_REF_SLOT_SIZE,
    .stateAddress        = EMBR_REF_STATE_ADDRESS,
    .stateSectorIndex    = EMBR_REF_STATE_SECTOR_INDEX,
    .programGranuleBytes = RefProgramGranule,
    .stateWordStride     = 4U,
    .bStrictEcc          = false,
    /* The slot body is an ESP-IDF app image (0xE9 header) on either core. */
    .arch           = EMBR_BOOT_ARCH_XTENSA,
    .ramStart       = 0U,
    .mailboxAddress = 0U,
};

/* ==== Public Function Implementations ===================================== */

const embrBootLayout_t *
embrRefEspBoardLayout
(
    void
)
{
    if (!sBSectorsInit)
    {
        embrRefFillSectors(
            &sSectors[0], 1U, EMBR_REF_STATE_SECTOR_INDEX,
            EMBR_REF_STATE_ADDRESS, EMBR_REF_SECTOR_SIZE
        );
        embrRefFillSectors(
            &sSectors[EMBR_REF_SLOT_FIRST_SECTOR], EMBR_REF_SLOT_SECTOR_COUNT,
            REF_SLOT_FIRST_ADDRESS / EMBR_REF_SECTOR_SIZE,
            REF_SLOT_FIRST_ADDRESS, EMBR_REF_SECTOR_SIZE
        );
        sBSectorsInit = true;
    }
    return &kLayout;
}
