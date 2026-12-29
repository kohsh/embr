/**
 * @file slot_layout.h
 * @ingroup embr_boot_contract
 * @brief The app slot's layout and its write-once state words, shared by the
 *        bootloader and the apps it starts.
 *
 * The slot holds the image header (256 bytes), the state area (256 bytes) and
 * the body. Each state word reads `0xFFFFFFFF` after an erase (unset), is
 * programmed at most once to its own value (set), and any other value is torn:
 * a program was cut short. See `docs/design/embr_boot_design.md` §4.3.
 *
 * @defgroup embr_boot_contract Boot Contract (C11)
 * @brief What the bootloader and apps share: the app slot's state words, the RAM mailbox and the bootloader's info block.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Offset of the image header in the slot. @since boot_contract 1.0.0 */
#define EMBR_BOOT_SLOT_OFF_HEADER 0x000U
/** @brief Offset of the state area in the slot. @since boot_contract 1.0.0 */
#define EMBR_BOOT_SLOT_OFF_STATE 0x100U
/**
 * @brief Offset of the body (the app's vector table) in the slot.
 * @since boot_contract 1.0.0
 */
#define EMBR_BOOT_SLOT_OFF_BODY 0x200U

/** @name State word offsets in the slot
 *  @{
 * @since boot_contract 1.0.0
 */
#define EMBR_BOOT_SLOT_OFF_UPLOAD_OPEN 0x100U
#define EMBR_BOOT_SLOT_OFF_CONSENTED   0x104U
#define EMBR_BOOT_SLOT_OFF_TRIAL0      0x108U
#define EMBR_BOOT_SLOT_OFF_CONFIRMED   0x114U
/** @} */

/** @brief Number of trial boots a new app gets. @since boot_contract 1.0.0 */
#define EMBR_BOOT_SLOT_TRIALS 3U

/** @brief An erased (unset) state word. @since boot_contract 1.0.0 */
#define EMBR_BOOT_SLOT_WORD_ERASED 0xFFFFFFFFUL

/** @name Set values (each programmable from erased, each distinct)
 *  @{
 * @since boot_contract 1.0.0
 */
#define EMBR_BOOT_SLOT_SET_UPLOAD_OPEN 0x4E45504FUL
#define EMBR_BOOT_SLOT_SET_CONSENTED   0x534E4F43UL
#define EMBR_BOOT_SLOT_SET_TRIAL       0x4C525400UL
#define EMBR_BOOT_SLOT_SET_CONFIRMED   0x464E4F43UL
/** @} */

/* ==== Types =============================================================== */

/**
 * @brief Logical indices of write-once slot state words, indexed by
 *        embrBootSlotStateOffset().
 * @since boot_contract 2.0.0
 */
typedef enum embrBootStateIndex
{
    EMBR_BOOT_STATE_IDX_UPLOAD_OPEN = 0U,
    EMBR_BOOT_STATE_IDX_CONSENTED   = 1U,
    EMBR_BOOT_STATE_IDX_TRIAL0      = 2U,
    EMBR_BOOT_STATE_IDX_TRIAL1      = 3U,
    EMBR_BOOT_STATE_IDX_TRIAL2      = 4U,
    EMBR_BOOT_STATE_IDX_CONFIRMED   = 5U,
    EMBR_BOOT_STATE_IDX_COUNT       = 6U,
} embrBootStateIndex_t;

/** @brief How a state word reads. @since boot_contract 1.0.0 */
typedef enum embrBootSlotWord
{
    /** @brief Erased. */
    EMBR_BOOT_SLOT_WORD_UNSET = 0,
    /** @brief Exactly its set value. */
    EMBR_BOOT_SLOT_WORD_SET = 1,
    /** @brief Anything else: a cut program. */
    EMBR_BOOT_SLOT_WORD_TORN = 2,
} embrBootSlotWord_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Byte offset of state word @p stateIdx from the state area base
 *        for a flash geometry with @p stride bytes between state words.
 * @since boot_contract 2.0.0
 */
static inline uint32_t
embrBootSlotStateOffset(
    uint32_t stateIdx,
    uint16_t stride
)
{
    return stateIdx * (uint32_t)stride;
}

/**
 * @brief Bytes to program for one state word: the smaller of @p granule (the
 *        layout's `programGranuleBytes`) and @p stride (its
 *        `stateWordStride`), each 4 when 0.
 *
 * A write that long, at the word's own address, stays within the word's
 * stride: it never runs over the next word, nor across a page. The body and
 * the header are programmed in whole granules.
 * @since boot_contract 2.2.0
 */
static inline uint16_t
embrBootSlotStateProgramBytes(
    uint16_t granule,
    uint16_t stride
)
{
    const uint16_t g = (granule != 0U) ? granule : 4U;
    const uint16_t s = (stride != 0U) ? stride : 4U;
    return (g < s) ? g : s;
}

/**
 * @brief Classifies @p value against the word's @p setValue.
 * @since boot_contract 1.0.0
 */
embrBootSlotWord_t embrBootSlotClassify(uint32_t value, uint32_t setValue);

#ifdef __cplusplus
}
#endif
