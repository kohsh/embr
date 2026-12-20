/**
 * @file board.c
 * @ingroup embr_reference_esp32s3_board
 * @brief The ESP32-S3 reference board's Embr Boot layout.
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/esp32s3/board.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>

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
embrRefEsp32s3BoardLayout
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
