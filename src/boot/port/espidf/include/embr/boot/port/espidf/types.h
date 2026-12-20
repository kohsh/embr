/**
 * @file types.h
 * @ingroup embr_boot_port_espidf
 * @brief Board description types for the ESP-IDF boot port.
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
 * @brief A GPIO pad.
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrLiteEspidfPin
{
    /** @brief The GPIO number. */
    uint8_t gpio;
} embrLitePin_t;

/**
 * @brief The update-mode clock (ESP-IDF sets the clocks: kept for the
 *        common bootloader flow).
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrLiteEspidfClock
{
    /** @brief Expected CPU frequency in Hz, or 0 for whatever runs. */
    uint32_t cpuHz;
} embrLiteClock_t;

/**
 * @brief The update button.
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrLiteEspidfButton
{
    /** @brief Its pad. */
    embrLitePin_t pin;
    /** @brief True when pressing pulls the pad low. */
    bool bActiveLow;
} embrLiteButton_t;

/**
 * @brief The USB OTG controller used for update mode.
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrLiteEspidfUsb
{
    /** @brief ESP interrupt level 1–3 (0 = 1). */
    uint8_t irqLevel;
} embrLiteUsb_t;

/**
 * @brief The USB device's identity.
 * @since boot_port_espidf 1.0.0
 */
typedef struct embrLiteEspidfUsbIdentity
{
    /** @brief USB `idVendor`. */
    uint16_t vid;
    /** @brief USB `idProduct`. */
    uint16_t pid;
    /** @brief USB `bcdDevice`. */
    uint16_t bcdDevice;
    /** @brief Manufacturer string. */
    const char *pManufacturer;
    /** @brief Product string. */
    const char *pProduct;
    /** @brief Prefix of the serial number (then 12 hex digits of the UID). */
    const char *pSerialPrefix;
} embrLiteUsbIdentity_t;

#ifdef __cplusplus
}
#endif
