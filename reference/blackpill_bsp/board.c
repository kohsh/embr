/**
 * @file board.c
 * @brief The reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/contract/slot_layout.h>
#include <embr/reference/blackpill/board.h>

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

/* ==== Private Variables =================================================== */

static const embrBootSector_t kSectors[EMBR_REF_SECTOR_COUNT] = {
    {0U, 0x08000000UL, 16UL * 1024UL},  {1U, 0x08004000UL, 16UL * 1024UL},
    {2U, 0x08008000UL, 16UL * 1024UL},  {3U, 0x0800C000UL, 16UL * 1024UL},
    {4U, 0x08010000UL, 64UL * 1024UL},  {5U, 0x08020000UL, 128UL * 1024UL},
    {6U, 0x08040000UL, 128UL * 1024UL}, {7U, 0x08060000UL, 128UL * 1024UL},
};

static const embrBootLayout_t kLayout = {
    .pSectors            = kSectors,
    .sectorCount         = EMBR_REF_SECTOR_COUNT,
    .slotFirstSector     = EMBR_REF_SLOT_FIRST_SECTOR,
    .slotAddress         = EMBR_REF_SLOT_ADDRESS,
    .slotSize            = EMBR_REF_SLOT_SIZE,
    .stateAddress        = EMBR_REF_SLOT_ADDRESS + EMBR_BOOT_SLOT_OFF_STATE,
    .stateSectorIndex    = UINT32_MAX,
    .programGranuleBytes = 4U,
    .stateWordStride     = 4U,
    .bStrictEcc          = false,
    .arch                = EMBR_BOOT_ARCH_ARM_CORTEX_M,
    .ramStart            = EMBR_REF_RAM_START,
    .mailboxAddress      = EMBR_REF_MAILBOX_ADDRESS,
};

/* ==== Public Function Implementations ===================================== */

const embrBootLayout_t *
embrRefBoardLayout
(
    void
)
{
    return &kLayout;
}
