/**
 * @file usb_cdc.h
 * @ingroup embr_lite_stm32f4
 * @brief A USB CDC-ACM serial port on OTG_FS, and nothing more: one fixed
 *        configuration (a notification endpoint and a bulk pair), written on
 *        the registers (RM0383 §22) with no USB stack beneath it.
 *
 * The OTG_FS interrupt does the USB work: enumeration, the CDC requests and
 * moving packets. The caller only reads and writes bytes. The 1200-baud
 * touch (open at 1200 baud, then drop DTR) is reported once, for an app
 * that restarts into its bootloader on it.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32f4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief The identity the port enumerates with. @since lite_stm32f4 1.0.0 */
typedef struct embrLiteUsbIdentity
{
    /** @brief idVendor. */
    uint16_t vid;
    /** @brief idProduct. */
    uint16_t pid;
    /** @brief bcdDevice. */
    uint16_t bcdDevice;
    /** @brief The manufacturer string (ASCII, at most 31 characters). */
    const char *pManufacturer;
    /** @brief The product string (ASCII, at most 31 characters). */
    const char *pProduct;
    /** @brief Prepended to 12 hex digits of the chip's unique ID for the
     *         serial number (at most 19 characters). */
    const char *pSerialPrefix;
} embrLiteUsbIdentity_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts the port on @p pUsb's pins as @p pIdentity (both must
 *        outlive it). Needs the 48 MHz clock (embrLiteClockInit()).
 *        False if the core doesn't come out of reset.
 * @since lite_stm32f4 1.0.0
 */
bool embrLiteUsbStart(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
);

/**
 * @brief Copies up to @p maxLen received bytes; returns how many.
 * @since lite_stm32f4 1.0.0
 */
size_t embrLiteUsbRead(uint8_t *pDst, size_t maxLen);

/**
 * @brief Sends @p len bytes, in packets; false if the host isn't listening
 *        (not configured, suspended, or not taking packets).
 * @since lite_stm32f4 1.0.0
 */
bool embrLiteUsbWrite(const uint8_t *pData, size_t len);

/**
 * @brief The host's line-coding baud rate (115200 until it sets one).
 * @since lite_stm32f4 1.0.0
 */
uint32_t embrLiteUsbBaud(void);

/**
 * @brief True while the host holds DTR (its port is open).
 * @since lite_stm32f4 1.0.0
 */
bool embrLiteUsbDtr(void);

/**
 * @brief True once after the host drops DTR at 1200 baud (the touch).
 *
 * Safe to call from the main loop while the port's interrupt runs: a touch
 * that arrives during the call is kept for the next one (before
 * lite_stm32f4 1.0.1 it could be lost).
 * @since lite_stm32f4 1.0.0
 */
bool embrLiteUsbTakeTouch(void);

/**
 * @brief Leaves the bus at once and resets the controller.
 * @since lite_stm32f4 1.0.0
 */
void embrLiteUsbStop(void);

#ifdef __cplusplus
}
#endif
