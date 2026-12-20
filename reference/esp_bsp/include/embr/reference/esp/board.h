/**
 * @file board.h
 * @ingroup embr_reference_esp_board
 * @brief The ESP reference boards' identity and flash map, Embr Boot's
 *        layout over ESP-IDF's partition table (partitions.csv): the same on
 *        both boards but for the board's own data (board_data.h: its board
 *        ID, flash size, bootloader offset, BOOT button and USB product).
 *
 * Addresses are flash offsets:
 * | Offset    | Size      | What                                   |
 * | :-------- | :-------- | :------------------------------------- |
 * | 0x2000 (P4), 0x0 (S3) | to 0x10000 | ESP-IDF 2nd-stage bootloader (+ Embr) |
 * | 0x10000   | 0x1000    | partition table                        |
 * | 0x11000   | 0x6000    | nvs                                    |
 * | 0x17000   | 0x1000    | bl_info: the bootloader's info block   |
 * | 0x18000   | 0x1000    | bl_state: Embr Boot's state sector     |
 * | 0x20000   | 0x6F000   | factory: the update-mode app           |
 * | 0x8F000   | 0x1000    | embr_hdr: the slot header (0x8FE00)    |
 * | 0x90000   | 0x200000  | ota_0: the app body                    |
 *
 * One set of sources serves both boards, as one does both ISAs of the Pico
 * 2: each board's targets add its own `<board>/include`, which holds its
 * board_data.h.
 *
 * @defgroup embr_reference_esp_board Reference Boards: ESP32-P4 and ESP32-S3 (C11)
 * @brief The ESP reference boards' flash map, app slot, and USB identity,
 *        over ESP-IDF's partition table.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/core/bl_layout.h>
#include <embr/reference/esp/board_data.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @name The flash map (offsets)
 *  @{
 *
 */
#define EMBR_REF_FLASH_BASE         0x00000000UL
#define EMBR_REF_SECTOR_SIZE        4096UL
#define EMBR_REF_INFO_BLOCK_ADDRESS 0x00017000UL
#define EMBR_REF_STATE_ADDRESS      0x00018000UL
#define EMBR_REF_STATE_SECTOR_INDEX 0x18U
#define EMBR_REF_FACTORY_ADDRESS    0x00020000UL
#define EMBR_REF_SLOT_ADDRESS       0x0008FE00UL
#define EMBR_REF_SLOT_SIZE          0x00200200UL
#define EMBR_REF_APP_LOAD_ADDRESS   0x00090000UL
#define EMBR_REF_SLOT_FIRST_SECTOR  1U
#define EMBR_REF_SLOT_SECTOR_COUNT  0x201U
#define EMBR_REF_SECTOR_COUNT       (1U + EMBR_REF_SLOT_SECTOR_COUNT)
/** @} */

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The board's Embr Boot layout (the state sector, then the slot's
 *        sectors).
 */
const embrBootLayout_t *embrRefEspBoardLayout(void);

#ifdef __cplusplus
}
#endif
