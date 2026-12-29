/**
 * @file bl_hal.h
 * @ingroup embr_boot_core
 * @brief What the bootloader core needs from a platform, and how it is
 *        configured.
 *
 * The core never touches hardware: the STM32F4 bootloader implements these
 * functions on registers, and the host simulator on a strict fake flash. The
 * core never resets the chip or jumps either; it returns what to do and the
 * platform does it.
 *
 * @defgroup embr_boot_core Bootloader Core (C11)
 * @brief The platform-free bootloader: the boot decision and the update-mode session, over a HAL that the firmware or the host simulator supplies.
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <embr/boot/core/bl_layout.h>
#include <embr/boot/image/image_crypto.h>
#include <embr/boot/protocol/bl_protocol.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief The most public keys a bootloader holds. @since boot_core 1.0.0 */
#define EMBR_BOOT_MAX_KEYS 2U

/*
 * The option-byte report (`INFO` offset 60, embrBootHal_t::optionBytes):
 * bits 0-7 one per write-protected sector, bits 8-9 the raw BOR_LEV field
 * (0b00 = level 3, about 2.7 V; 0b11 = off), bits 16-23 the RDP byte
 * (0xAA = level 0).
 */
/**
 * @brief Option-byte report: write-protected sectors field.
 * @since boot_core 1.0.0
 */
#define EMBR_BOOT_OPT_WRP_MASK 0xFFUL
/**
 * @brief Option-byte report: raw BOR_LEV field position.
 * @since boot_core 1.0.0
 */
#define EMBR_BOOT_OPT_BOR_SHIFT 8U
/** @brief Option-byte report: raw BOR_LEV field mask. @since boot_core 1.0.0 */
#define EMBR_BOOT_OPT_BOR_MASK 0x3UL
/** @brief Option-byte report: RDP byte position. @since boot_core 1.0.0 */
#define EMBR_BOOT_OPT_RDP_SHIFT 16U
/**
 * @brief Portable option-byte report bit: bootloader flash write protection active.
 * @since boot_core 2.0.0
 */
#define EMBR_BOOT_OPT_PORTABLE_PROT (1UL << 24U)
/**
 * @brief Portable option-byte report bit: brown-out / power-safe active.
 * @since boot_core 2.0.0
 */
#define EMBR_BOOT_OPT_PORTABLE_BOR (1UL << 25U)

/* ==== Types =============================================================== */

/** @brief The state of a background erase. @since boot_core 1.0.0 */
typedef enum embrBootEraseState
{
    EMBR_BOOT_ERASE_DONE  = 0,
    EMBR_BOOT_ERASE_BUSY  = 1,
    EMBR_BOOT_ERASE_ERROR = 2,
} embrBootEraseState_t;

/** @brief What the bootloader's screen shows. @since boot_core 1.0.0 */
typedef struct embrBootView
{
    /** @brief #embrBootState_t. */
    uint8_t state;
    /** @brief #embrBootEntryReason_t. */
    uint8_t reason;
    /** @brief 0–100 during an erase or upload. */
    uint8_t percent;
    /** @brief The last error, a #embrBootStatus_t (0 if none). */
    uint8_t lastError;
} embrBootView_t;

/**
 * @brief The platform's functions. All are required unless marked optional.
 * @since boot_core 2.0.0
 */
typedef struct embrBootHal
{
    /** @brief Passed to every function. */
    void *pCtx;

    /** @brief Reads flash (a weakly programmed bit may read either way). */
    void (*flashRead)(void *pCtx, uint32_t address, uint8_t *pOut, size_t len);
    /**
     * @brief Programs @p len bytes at @p address, blocking: a whole number
     *        of the layout's `programGranuleBytes` at an address aligned to
     *        it, or one state word's embrBootSlotStateProgramBytes() at its
     *        own address.
     * @return False on a flash error flag or alignment violation.
     */
    bool (*flashProgram)(
        void          *pCtx,
        uint32_t       address,
        const uint8_t *pData,
        size_t         len
    );
    /** @brief Starts erasing the erase unit with controller number @p eraseUnitIndex. */
    bool (*flashEraseStart)(void *pCtx, uint32_t eraseUnitIndex);
    /** @brief Polls the erase started last. */
    embrBootEraseState_t (*flashErasePoll)(void *pCtx);
    /** @brief CRC-32/MPEG-2 of @p len bytes of flash at @p address, from the reset value. */
    uint32_t (*flashCrc)(void *pCtx, uint32_t address, uint32_t len);

    /** @brief Milliseconds since an arbitrary start (wraps). */
    uint32_t (*nowMs)(void *pCtx);
    /** @brief Refreshes the watchdog. */
    void (*watchdogKick)(void *pCtx);
    /** @brief True while the board's update button is down. */
    bool (*buttonDown)(void *pCtx);
    /** @brief Sends bytes to the host. */
    void (*transportWrite)(void *pCtx, const uint8_t *pData, size_t len);
    /** @brief Optional: shows @p pView on the screen. */
    void (*display)(void *pCtx, const embrBootView_t *pView);
    /** @brief The option-byte report for `INFO` (embrBootInfo_t::optionBytes). */
    uint32_t (*optionBytes)(void *pCtx);
    /**
     * @brief Optional, with wakeMarkWrite(), for embrBootConfig_t::bWakeHeaderOnly: one word
     *        that is kept while the chip is off, and lost without power.
     * @since boot_core 2.1.0
     */
    uint32_t (*wakeMarkRead)(void *pCtx);
    /** @brief Keeps @p mark; 0 is none. @since boot_core 2.1.0 */
    void (*wakeMarkWrite)(void *pCtx, uint32_t mark);
} embrBootHal_t;

/** @brief The bootloader's configuration. @since boot_core 1.0.0 */
typedef struct embrBootConfig
{
    /** @brief The memory map. */
    const embrBootLayout_t *pLayout;
    /** @brief The board ID images must carry. */
    uint32_t boardId;
    /** @brief The bootloader's own version. */
    uint32_t bootloaderVersion;
    /** @brief `EMBR_BOOT_CAP_*` bits reported in `INFO`. */
    uint32_t capabilities;
    /** @brief The bootloader's git commit (for `INFO`). */
    uint8_t gitSha[20];
    /** @brief The MCU's unique ID. */
    uint8_t uid[EMBR_BOOT_UID_SIZE];
    /** @brief Number of public keys. */
    uint8_t keyCount;
    /** @brief The key ID of each public key. */
    uint8_t keyIds[EMBR_BOOT_MAX_KEYS];
    /** @brief Ed25519 public keys. */
    uint8_t publicKeys[EMBR_BOOT_MAX_KEYS][EMBR_BOOT_IMAGE_PUBLIC_KEY_SIZE];
    /** @brief Refuse writes unless BOR is at level 3 (raw BOR_LEV 0b00, D11). */
    bool bRequireBor;
    /** @brief How long the button must be held at reset. */
    uint32_t buttonHoldMs;
    /** @brief Update mode returns to a confirmed app after this long without `BEGIN`. */
    uint32_t idleTimeoutMs;
    /** @brief How long the consent prompt waits for a press. */
    uint32_t consentTimeoutMs;
    /**
     * @brief Starts an app faster when the chip wakes from being off
     *        (#EMBR_BOOT_RESET_WAKE): without the CRC of its body, if that was right at the
     *        start before and the header is still the same. Flash that goes bad during the
     *        sleep is then only found at the next start of another kind. embrBootConfigDefaults()
     *        sets what the CMake option `EMBR_BOOT_WAKE_CHECK` says: `full` (default) or
     *        `header`.
     * @since boot_core 2.1.0
     */
    bool bWakeHeaderOnly;
} embrBootConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Fills @p pConfig with the plan's defaults for @p pLayout (no keys).
 * @since boot_core 1.0.0
 */
void embrBootConfigDefaults(
    embrBootConfig_t       *pConfig,
    const embrBootLayout_t *pLayout
);

#ifdef __cplusplus
}
#endif
