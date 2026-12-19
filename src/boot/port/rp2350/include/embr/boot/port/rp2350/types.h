/**
 * @file types.h
 * @ingroup embr_boot_port_rp2350
 * @brief Lightweight board descriptors for Embr Boot's RP2350 port: GPIO pin,
 *        clock, update button, USB identity, and optional ST7789 panel.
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
 * @brief Flat RP2350 GPIO pin identifier (`0..47`).
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350Pin
{
    uint8_t gpio;
} embrLitePin_t;

/**
 * @brief System clock configuration for RP2350 update mode.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350Clock
{
    /** @brief Target SYSCLK frequency in Hz (0 = 150 MHz default). */
    uint32_t sysclkHz;
} embrLiteClock_t;

/**
 * @brief Update/consent push button descriptor.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350Button
{
    embrLitePin_t pin;
    bool          bActiveLow;
} embrLiteButton_t;

/**
 * @brief RP2350 USB controller configuration.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350Usb
{
    uint8_t irqPriority;
} embrLiteUsb_t;

/**
 * @brief USB device descriptor identity for CDC-ACM enumeration.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350UsbIdentity
{
    uint16_t    vid;
    uint16_t    pid;
    uint16_t    bcdDevice;
    const char *pManufacturer;
    const char *pProduct;
    const char *pSerialPrefix;
} embrLiteUsbIdentity_t;

/**
 * @brief ST7789 SPI display descriptor for opt-in bootloader status screens.
 * @since boot_port_rp2350 1.0.0
 */
typedef struct embrLiteRp2350Lcd
{
    /** @brief SPI controller index (`0` for spi0, `1` for spi1). */
    uint8_t       spiInstance;
    uint32_t      baudHz;
    embrLitePin_t sck;
    embrLitePin_t mosi;
    embrLitePin_t cs;
    embrLitePin_t dc;
    embrLitePin_t rst;
    embrLitePin_t backlight;
    uint8_t       madctl;
    uint16_t      width;
    uint16_t      height;
} embrLiteLcd_t;

#ifdef __cplusplus
}
#endif
