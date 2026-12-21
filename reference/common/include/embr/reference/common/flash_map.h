/**
 * @file flash_map.h
 * @ingroup embr_reference_common
 * @brief The compile-time checks of a reference board's flash map, and the
 *        helper that fills the uniform part of its sector table.
 *
 * A board's `board.h` names its map with the same macros
 * (`EMBR_REF_FLASH_BASE`, `EMBR_REF_FLASH_SIZE`, `EMBR_REF_SLOT_ADDRESS`,
 * `EMBR_REF_SLOT_SIZE`, `EMBR_REF_APP_LOAD_ADDRESS`,
 * `EMBR_REF_INFO_BLOCK_ADDRESS` and, with a reboot mailbox in RAM,
 * `EMBR_REF_RAM_START`, `EMBR_REF_RAM_SIZE` and `EMBR_REF_MAILBOX_ADDRESS`);
 * its `board.c` runs the checks its map needs at file scope, each followed by
 * a semicolon.
 *
 * @defgroup embr_reference_common Reference Boards: Shared (C11)
 * @brief What every reference board's support package shares: the flash-map
 *        checks, the sector table helper, the USB identity's common strings
 *        and the test signing key.
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <embr/boot/core/bl_layout.h>

/* ==== Standard Library Includes =========================================== */

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Checks what every board's map holds to: the slot lies in flash, the
 *        app starts one 512-byte header sector into it, and the bootloader's
 *        info block lies below it.
 */
#define EMBR_REF_CHECK_FLASH_MAP()                                             \
    _Static_assert(                                                            \
        EMBR_REF_SLOT_ADDRESS + EMBR_REF_SLOT_SIZE <=                          \
            EMBR_REF_FLASH_BASE + EMBR_REF_FLASH_SIZE,                         \
        "the update slot ends past the flash"                                  \
    );                                                                         \
    _Static_assert(                                                            \
        EMBR_REF_APP_LOAD_ADDRESS == EMBR_REF_SLOT_ADDRESS + 0x200UL,          \
        "the app must start one 512-byte header sector into the slot"          \
    );                                                                         \
    _Static_assert(                                                            \
        EMBR_REF_INFO_BLOCK_ADDRESS < EMBR_REF_SLOT_ADDRESS,                   \
        "the bootloader info block must lie below the slot"                    \
    )

/** @brief Checks that the reboot mailbox (64 bytes) lies in RAM. */
#define EMBR_REF_CHECK_MAILBOX()                                               \
    _Static_assert(                                                            \
        EMBR_REF_MAILBOX_ADDRESS >= EMBR_REF_RAM_START,                        \
        "the reboot mailbox must lie in RAM"                                   \
    );                                                                         \
    _Static_assert(                                                            \
        EMBR_REF_MAILBOX_ADDRESS + 64UL <=                                     \
            EMBR_REF_RAM_START + EMBR_REF_RAM_SIZE,                            \
        "the reboot mailbox must lie in RAM"                                   \
    )

/**
 * @brief Checks that @p address starts erase sector @p index, sectors being
 *        @p sectorSize bytes from the flash base; @p message says what not.
 */
#define EMBR_REF_CHECK_SECTOR_AT(address, index, sectorSize, message)          \
    _Static_assert(                                                            \
        (address) == EMBR_REF_FLASH_BASE + ((index) * (sectorSize)), message   \
    )

/* ==== Public Function Implementations ===================================== */

/**
 * @brief Fills @p count sectors of @p sectorSize bytes from @p address, the
 *        first being erase sector @p firstIndex: the uniform run of a board's
 *        sector table.
 */
static inline void
embrRefFillSectors(
    embrBootSector_t *pSectors,
    uint32_t          count,
    uint32_t          firstIndex,
    uint32_t          address,
    uint32_t          sectorSize
)
{
    for (uint32_t i = 0U; i < count; ++i)
    {
        pSectors[i].index   = firstIndex + i;
        pSectors[i].address = address + (i * sectorSize);
        pSectors[i].size    = sectorSize;
    }
}

#ifdef __cplusplus
}
#endif
