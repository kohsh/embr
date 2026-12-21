/**
 * @file board.h
 * @ingroup embr_reference_blackpill_board
 * @brief Embr's STM32F411CE reference board, the STM32F411CE Black Pill: flash sectors, the app slot, RAM bounds and the mailbox address.
 *
 * Pure data, so the host simulator models exactly the map the firmware uses.
 * Embr's own tests and CI use it; products never link it. Copy it when
 * porting Embr Boot to a board.
 *
 * @defgroup embr_reference_blackpill_board Reference Board: STM32F411CE Black Pill (C11)
 * @brief The board's flash map, app slot and RAM bounds, shared by its
 *        firmware and the host simulator.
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

/** @brief The board ID images must carry. */
#define EMBR_REF_BOARD_ID 0x0F411E01UL

/** @brief Flash base address. */
#define EMBR_REF_FLASH_BASE 0x08000000UL
/** @brief Flash size (512 KB). */
#define EMBR_REF_FLASH_SIZE (512UL * 1024UL)
/** @brief Number of flash sectors (16, 16, 16, 16, 64, 128, 128, 128 KB). */
#define EMBR_REF_SECTOR_COUNT 8U

/** @brief The app slot: sectors 4-7 (448 KB). */
#define EMBR_REF_SLOT_ADDRESS 0x08010000UL
/** @brief The app slot's size. */
#define EMBR_REF_SLOT_SIZE (448UL * 1024UL)
/** @brief The first sector of the slot. */
#define EMBR_REF_SLOT_FIRST_SECTOR 4U

/** @brief Where app bodies are linked (slot + 0x200). */
#define EMBR_REF_APP_LOAD_ADDRESS 0x08010200UL

/** @brief SRAM start. */
#define EMBR_REF_RAM_START 0x20000000UL
/** @brief SRAM size (128 KB). */
#define EMBR_REF_RAM_SIZE (128UL * 1024UL)
/** @brief The mailbox: the top 64 bytes of SRAM. */
#define EMBR_REF_MAILBOX_ADDRESS 0x2001FFC0UL

/** @brief The bootloader info block (after the bootloader's vector table). */
#define EMBR_REF_INFO_BLOCK_ADDRESS 0x08000200UL

/* ==== Public Function Declarations ======================================== */

/** @brief The STM32F411CE's layout. */
const embrBootLayout_t *embrRefBlackPillBoardLayout(void);

#ifdef __cplusplus
}
#endif
