/**
 * @file usb_cdc.h
 * @ingroup embr_lite_stm32g4
 * @brief A USB CDC-ACM serial port on STM32G4 RM0440 §48 `USB_FS` (`0x40005C00`
 *        + 1 KB PMA SRAM at `0x40006000`): one fixed configuration (a
 *        notification endpoint and a bulk pair), written on the registers with
 *        no USB stack beneath it.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/lite/stm32g4/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief The identity the port enumerates with. @since lite_stm32g4 1.0.0 */
typedef struct embrLiteG4UsbIdentity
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
 * @brief Starts the port on @p pUsb as @p pIdentity (both must outlive it).
 *        Needs the 48 MHz USB clock (embrLiteClockInit()).
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteUsbStart(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
);

/**
 * @brief Copies up to @p maxLen received bytes; returns how many.
 * @since lite_stm32g4 1.0.0
 */
size_t embrLiteUsbRead(uint8_t *pDst, size_t maxLen);

/**
 * @brief Sends @p len bytes, in packets; false if the host isn't listening
 *        (not configured, suspended, or not taking packets).
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteUsbWrite(const uint8_t *pData, size_t len);

/**
 * @brief The host's line-coding baud rate (115200 until it sets one).
 * @since lite_stm32g4 1.0.0
 */
uint32_t embrLiteUsbBaud(void);

/**
 * @brief True while the host holds DTR (its port is open).
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteUsbDtr(void);

/**
 * @brief True once after the host drops DTR at 1200 baud (the touch).
 *        Reads and clears with interrupts masked so a touch is never lost.
 * @since lite_stm32g4 1.0.0
 */
bool embrLiteUsbTakeTouch(void);

/**
 * @brief Leaves the bus at once (clears `BCDR.DPPU`) and resets the
 *        controller.
 * @since lite_stm32g4 1.0.0
 */
void embrLiteUsbStop(void);

#ifdef __cplusplus
}
#endif
