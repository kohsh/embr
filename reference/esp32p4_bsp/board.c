/**
 * @file board.c
 * @ingroup embr_reference_esp32p4_board
 * @brief The ESP32-P4 reference board's Embr Boot layout.
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/esp32p4/board.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

/* The flash map, checked at compile time: the slot lies in flash, below it
 * the info block, and the app starts one 512-byte header sector into it. */
_Static_assert(
    EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE <= 0UL + EMBR_REF_FLASH_SIZE,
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
    (EMBR_REF_APP_LOAD_ADDRESS % 0x10000UL) == 0U,
    "the app (ota_0) must be 64 KB-aligned for the flash MMU"
);
_Static_assert(
    (EMBR_REF_FACTORY_ADDRESS % 0x10000UL) == 0U,
    "the factory app must be 64 KB-aligned"
);
_Static_assert(
    EMBR_REF_STATE_ADDRESS == EMBR_REF_STATE_SECTOR_INDEX * 4096UL,
    "the state sector's index and address disagree"
);
_Static_assert(
    ((EMBR_REF_INFO_BLOCK_ADDRESS | EMBR_REF_STATE_ADDRESS) % 4096UL) == 0U,
    "the info block and state sector must be whole 4 KB sectors"
);
_Static_assert(
    EMBR_REF_STATE_ADDRESS < EMBR_REF_FACTORY_ADDRESS,
    "the state sector must lie below the factory app"
);
_Static_assert(
    ((EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE + 4095UL) / 4096UL) -
            (EMBR_REF_SLOT_ADDRESS / 4096UL) ==
        EMBR_REF_SLOT_SECTOR_COUNT,
    "the slot's sector count and extent disagree"
);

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
    .programGranuleBytes = 4U,
    .stateWordStride     = 4U,
    .bStrictEcc          = false,
    /* The slot body is an ESP-IDF app image (0xE9 header) on either core. */
    .arch           = EMBR_BOOT_ARCH_XTENSA,
    .ramStart       = 0U,
    .mailboxAddress = 0U,
};

/* ==== Public Function Implementations ===================================== */

const embrBootLayout_t *
embrRefEsp32p4BoardLayout
(
    void
)
{
    if (!sBSectorsInit)
    {
        sSectors[0].index    = EMBR_REF_STATE_SECTOR_INDEX;
        sSectors[0].address  = EMBR_REF_STATE_ADDRESS;
        sSectors[0].size     = 4096UL;
        const uint32_t first = EMBR_REF_SLOT_ADDRESS & ~4095UL;
        for (uint32_t i = 0U; i < EMBR_REF_SLOT_SECTOR_COUNT; ++i)
        {
            embrBootSector_t *pSector =
                &sSectors[EMBR_REF_SLOT_FIRST_SECTOR + i];
            pSector->address = first + (i * 4096UL);
            pSector->index   = pSector->address / 4096UL;
            pSector->size    = 4096UL;
        }
        sBSectorsInit = true;
    }
    return &kLayout;
}
