/**
 * @file board_data.h
 * @ingroup embr_reference_esp_board
 * @brief The ESP32-S3 reference board (Adafruit ESP32-S3 Feather)'s own
 *        data: its board ID, 4 MB flash, BOOT button and USB product.
 */
#pragma once

/** @brief The board ID packages carry. */
#define EMBR_REF_BOARD_ID 0xE5325301UL
/** @brief The flash size (4 MB). */
#define EMBR_REF_FLASH_SIZE (4UL * 1024UL * 1024UL)
/** @brief Where the chip's ROM loads ESP-IDF's 2nd-stage bootloader from. */
#define EMBR_REF_BOOTLOADER_OFFSET 0x0UL
/** @brief The BOOT strapping button (GPIO0, active low). */
#define EMBR_REF_BUTTON_PIN 0U
/** @brief USB product string. */
#define EMBR_REF_USB_PRODUCT_STR "Embr Boot ESP32-S3 Reference"
/** @brief USB product ID. */
#define EMBR_REF_USB_PID 0x4002U
