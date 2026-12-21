/**
 * @file board.c
 * @ingroup embr_reference_blackpill_board
 * @brief The STM32F411CE reference board's flash map for Embr Boot.
 */

/* ==== Application Includes ================================================ */

#include <embr/boot/contract/slot_layout.h>
#include <embr/reference/blackpill/board.h>
#include <embr/reference/common/flash_map.h>

/* The flash map, checked at compile time. */
EMBR_REF_CHECK_FLASH_MAP();
EMBR_REF_CHECK_MAILBOX();

/* ==== Private Variables =================================================== */

/* The F411's sectors: four of 16 KB, one of 64 KB, three of 128 KB. */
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
embrRefBlackPillBoardLayout
(
    void
)
{
    return &kLayout;
}
