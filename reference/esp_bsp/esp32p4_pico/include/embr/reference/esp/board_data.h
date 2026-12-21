/**
 * @file board_data.h
 * @ingroup embr_reference_esp_board
 * @brief The ESP32-P4 reference board (Waveshare ESP32-P4-Pico)'s own data:
 *        its board ID, 16 MB flash, BOOT button and USB product.
 */
#pragma once

/** @brief The board ID packages carry. */
#define EMBR_REF_BOARD_ID 0xE5329401UL
/** @brief The flash size (16 MB). */
#define EMBR_REF_FLASH_SIZE (16UL * 1024UL * 1024UL)
/** @brief Where the chip's ROM loads ESP-IDF's 2nd-stage bootloader from. */
#define EMBR_REF_BOOTLOADER_OFFSET 0x2000UL
/** @brief The BOOT strapping button (GPIO35, active low). */
#define EMBR_REF_BUTTON_PIN 35U
/** @brief USB product string. */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot ESP32-P4 Reference"
/** @brief USB product ID. */
#define EMBR_REF_USB_PID 0x4001U
