/**
 * @file bl_layout.h
 * @ingroup embr_boot_core
 * @brief The memory map the bootloader core works with; each board package
 *        provides one.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/**
 * @brief Target CPU architecture for app entry/vector validation in
 *        embrBootBoot().
 * @since boot_core 2.0.0
 */
typedef enum embrBootArch
{
    /** ARM Cortex-M vector table: `[initial_sp, reset_entry | 1]`. */
    EMBR_BOOT_ARCH_ARM_CORTEX_M = 0U,
    /** RISC-V entry point at start of body. */
    EMBR_BOOT_ARCH_RISCV = 1U,
    /** Xtensa / ESP-IDF application image header (`0xE9` magic). */
    EMBR_BOOT_ARCH_XTENSA = 2U,
} embrBootArch_t;

/** @brief One flash erase unit (sector or page). @since boot_core 2.0.0 */
typedef struct embrBootSector
{
    /** @brief The erase unit's number, as the flash controller names it. */
    uint32_t index;
    /** @brief Its first address. */
    uint32_t address;
    /** @brief Its size in bytes. */
    uint32_t size;
} embrBootSector_t;

/** @brief The memory map the bootloader works with. @since boot_core 2.0.0 */
typedef struct embrBootLayout
{
    /** @brief Every flash sector, in address order. */
    const embrBootSector_t *pSectors;
    /** @brief Number of entries in @ref pSectors. */
    uint32_t sectorCount;
    /** @brief Index in @ref pSectors of the slot's first sector. */
    uint32_t slotFirstSector;
    /** @brief The slot's address. */
    uint32_t slotAddress;
    /** @brief The slot's size. */
    uint32_t slotSize;
    /**
     * @brief Base address of the write-once state words (`slotAddress + 0x100`
     *        for inline layouts, or a dedicated state sector/partition).
     */
    uint32_t stateAddress;
    /**
     * @brief Erase unit index of the dedicated state sector, or `UINT32_MAX`
     *        when state words live inline inside @ref slotFirstSector.
     */
    uint32_t stateSectorIndex;
    /**
     * @brief What the flash programs at once, in bytes: a power of two (4, 8 or 256; 0 means
     *        4). The body and the header are programmed in whole granules. Not the flash's
     *        smallest unit: a small granule costs a read before, a program and a read after
     *        for each one (on a 256-byte page NOR flash, 4 is 64 times the flash operations).
     */
    uint16_t programGranuleBytes;
    /**
     * @brief Byte stride between consecutive state words (4, 8 or 256; 0 means 4): at least the
     *        smallest unit the flash can program, each programmed once (a strict-ECC part:
     *        at least its ECC word). A state word is programmed with
     *        embrBootSlotStateProgramBytes() bytes, never over the next one. Part of the
     *        layout in flash: the bootloader and the app must agree on it.
     */
    uint16_t stateWordStride;
    /**
     * @brief True on strict-ECC flash (e.g. STM32G4): never re-program a non-erased line. With
     *        a granule of 4 or 8 bytes only: the image's magic is written last, in a line of
     *        its own.
     */
    bool bStrictEcc;
    /** @brief Target CPU architecture for entry validation. */
    embrBootArch_t arch;
    /** @brief SRAM start (an app's initial stack pointer must be above it). */
    uint32_t ramStart;
    /** @brief The mailbox address (an app's stack must end at or below it). */
    uint32_t mailboxAddress;
} embrBootLayout_t;

#ifdef __cplusplus
}
#endif
