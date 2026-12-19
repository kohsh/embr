/**
 * @file bl_slot.h
 * @ingroup embr_boot_core
 * @brief Reading the app slot: its header, state words and checks, and the
 *        few writes the core makes to its state words.
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <embr/boot/contract/slot_layout.h>
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/image/image_header.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief What the slot holds, as read now. @since boot_core 1.0.0 */
typedef struct embrBootSlot
{
    /** @brief The header as read (magic included). */
    uint8_t header[EMBR_BOOT_IMAGE_HEADER_SIZE];
    /** @brief The magic reads exactly `"EMFW"`. */
    bool bMagic;
    /** @brief The header check without the magic. */
    embrBootImageHeaderVerdict_t verdict;
    /** @brief The `UPLOAD_OPEN` word. */
    embrBootSlotWord_t uploadOpen;
    /** @brief The `CONSENTED` word. */
    embrBootSlotWord_t consented;
    /** @brief Trial words that are not erased (a torn one counts as used). */
    uint8_t trialsUsed;
    /** @brief The `CONFIRMED` word. */
    embrBootSlotWord_t confirmed;
} embrBootSlot_t;

/* ==== Public Function Declarations ======================================== */

/** @brief Address of the body. @since boot_core 1.0.0 */
uint32_t embrBootBodyAddress(const embrBootConfig_t *pConfig);

/** @brief The largest body the slot holds. @since boot_core 1.0.0 */
uint32_t embrBootMaxBodySize(const embrBootConfig_t *pConfig);

/** @brief The limits uploads are checked against. @since boot_core 1.0.0 */
embrBootImageLimits_t embrBootLimits(const embrBootConfig_t *pConfig);

/**
 * @brief Reads the header and state words (not the body).
 * @since boot_core 1.0.0
 */
void embrBootSlotRead(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootSlot_t         *pSlot
);

/**
 * @brief Returns the flash address of state word @p stateIdx for @p pConfig's
 *        layout.
 * @since boot_core 2.0.0
 */
uint32_t embrBootSlotStateAddress(
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx
);

/**
 * @brief Reads state word @p stateIdx from the layout's state area.
 * @since boot_core 2.0.0
 */
uint32_t embrBootSlotReadState(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx
);

/**
 * @brief Programs @p value to state word @p stateIdx (padded to
 *        `programGranuleBytes` with `0xFF`) and reads it back. On non-ECC flash,
 *        re-programming a word that already reads @p value solidifies weak bits.
 * @return False on a flash error or a read-back mismatch.
 * @since boot_core 2.0.0
 */
bool embrBootSlotProgramState(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    embrBootStateIndex_t    stateIdx,
    uint32_t                value
);

/**
 * @brief True if the body's CRC matches the header's `body_crc`.
 * @since boot_core 1.0.0
 */
bool embrBootSlotBodyCrcMatches(
    const embrBootHal_t    *pHal,
    const embrBootConfig_t *pConfig,
    const uint8_t           header[EMBR_BOOT_IMAGE_HEADER_SIZE]
);

/**
 * @brief The signature policy of a header: 0 signed by a known key,
 *        1 needs consent, or -1 a bad signature from a known key.
 * @since boot_core 1.0.0
 */
int embrBootSignaturePolicy(
    const embrBootConfig_t *pConfig,
    const uint8_t           header[EMBR_BOOT_IMAGE_HEADER_SIZE]
);

#ifdef __cplusplus
}
#endif
