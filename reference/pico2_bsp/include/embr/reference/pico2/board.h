/**
 * @file board.h
 * @ingroup embr_reference_pico2_board
 * @brief Embr's RP2350 reference board (Raspberry Pi Pico 2): 4 MB QSPI
 *        flash (`1024 x 4 KB` sectors, `256`-byte page program), dedicated state
 *        sector at `0x10010000`, app slot at `0x10011000`, 520 KB SRAM, and
 *        mailbox at `0x20081FC0`.
 *
 * @defgroup embr_reference_pico2_board Reference Board: Pico 2 RP2350 (C11)
 * @brief The Pico 2 reference board's flash map, app slot, and RAM bounds,
 *        shared by ARM-S and Hazard3 RISC-V firmware and host tests.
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

/** @brief Board ID for `rp2350_pico2_arm` (`SPEC §4.1`). */
#define EMBR_REF_PICO2_ARM_BOARD_ID 0x23500E01UL
/** @brief Board ID for `rp2350_pico2_riscv` (`SPEC §4.1`). */
#define EMBR_REF_PICO2_RISCV_BOARD_ID 0x23500E02UL

#if defined(EMBR_REF_BOARD_RP2350_PICO2_RISCV)
#define EMBR_REF_BOARD_ID EMBR_REF_PICO2_RISCV_BOARD_ID
#else
#define EMBR_REF_BOARD_ID EMBR_REF_PICO2_ARM_BOARD_ID
#endif

/** @brief QSPI XIP flash base address. */
#define EMBR_REF_FLASH_BASE 0x10000000UL
/** @brief QSPI flash size (4 MB). */
#define EMBR_REF_FLASH_SIZE (4UL * 1024UL * 1024UL)
/** @brief Number of 4 KB erase sectors. */
#define EMBR_REF_SECTOR_COUNT 1024U
/** @brief The erase sector size. */
#define EMBR_REF_SECTOR_SIZE 4096UL

/** @brief Dedicated 4 KB state sector (sector 16). */
#define EMBR_REF_STATE_ADDRESS 0x10010000UL
/** @brief Erase index of the dedicated state sector. */
#define EMBR_REF_STATE_SECTOR_INDEX 16U

/** @brief App slot: sectors 17..1023 (`0x3EF000` bytes). */
#define EMBR_REF_SLOT_ADDRESS 0x10011000UL
/** @brief App slot size in bytes. */
#define EMBR_REF_SLOT_SIZE 0x003EF000UL
/** @brief First sector index of the app slot. */
#define EMBR_REF_SLOT_FIRST_SECTOR 17U

/** @brief Where app bodies are linked (`slot + 0x200`). */
#define EMBR_REF_APP_LOAD_ADDRESS 0x10011200UL

/** @brief SRAM start. */
#define EMBR_REF_RAM_START 0x20000000UL
/** @brief SRAM size (520 KB). */
#define EMBR_REF_RAM_SIZE 0x00082000UL
/** @brief Mailbox: top 64 bytes of SRAM. */
#define EMBR_REF_MAILBOX_ADDRESS 0x20081FC0UL

/** @brief Bootloader info block after PICOBIN IMAGE_DEF + vectors. */
#define EMBR_REF_INFO_BLOCK_ADDRESS 0x10000200UL

/* ==== Public Function Declarations ======================================== */

/** @brief Returns the RP2350 layout configured for @p arch. */
const embrBootLayout_t *embrRefPico2BoardLayout(embrBootArch_t arch);

#ifdef __cplusplus
}
#endif
