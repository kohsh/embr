/**
 * @file platform.h
 * @ingroup embr_boot_port_espidf
 * @brief Minimal ESP-IDF chip, clock, button, and USB CDC primitives used by
 *        the bootloader, the update-mode app, and test apps.
 *
 * The chip, clock, and button functions work in ESP-IDF's 2nd-stage
 * bootloader and in apps; the USB functions only in apps.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/espidf/types.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @name Reset cause bits matching embrBootMailbox_t::resetCause
 *  @{
 * @since boot_port_espidf 1.0.0
 */
#define EMBR_LITE_RESET_POWER    0x01UL
#define EMBR_LITE_RESET_PIN      0x02UL
#define EMBR_LITE_RESET_SOFTWARE 0x04UL
#define EMBR_LITE_RESET_WATCHDOG 0x08UL
#define EMBR_LITE_RESET_LOCKUP   0x10UL
/** @brief It was off, and a pin or the time woke it. @since boot_port_espidf 1.1.0 */
#define EMBR_LITE_RESET_WAKE 0x20UL
/** @} */

/** @name Portable option-byte report bits matching bl_hal.h
 *  @{
 * @since boot_port_espidf 1.0.0
 */
#define EMBR_LITE_OPT_PORTABLE_PROT (1UL << 24U)
#define EMBR_LITE_OPT_PORTABLE_BOR  (1UL << 25U)
/** @} */

/* ==== Public Function Declarations ======================================== */

/**
 * @brief (Re)arms the RTC watchdog with @p timeoutMs, resetting the whole
 *        system when it expires. @since boot_port_espidf 1.0.0
 */
void embrLiteChipWatchdogStart(uint32_t timeoutMs);

/** @brief Feeds the RTC watchdog. @since boot_port_espidf 1.0.0 */
void embrLiteChipWatchdogKick(void);

/**
 * @brief The last reset as `EMBR_LITE_RESET_*`: the chip's reset reason,
 *        refined by ESP-IDF's software reset hint (a panic counts as a
 *        lockup, a task or interrupt watchdog as a watchdog).
 * @since boot_port_espidf 1.0.0
 */
uint32_t embrLiteChipTakeResetCause(void);

/** @brief The word that embrLiteChipKeepWord() has written. @since boot_port_espidf 1.1.0 */
uint32_t embrLiteChipKeptWord(void);

/**
 * @brief Keeps @p word while the chip is off, where `embr/hal/retained.h` leaves it alone.
 * @since boot_port_espidf 1.1.0
 */
void embrLiteChipKeepWord(uint32_t word);

/** @brief 12 bytes of chip identity from the factory MAC (apps only). @since boot_port_espidf 1.0.0 */
void embrLiteChipUid(uint8_t uidOut[12]);

/** @brief Reads @p len bytes of flash at offset @p address. @since boot_port_espidf 1.0.0 */
bool embrLiteChipFlashRead(uint32_t address, void *pOut, size_t len);

/**
 * @brief CRC-32/MPEG-2 over @p len bytes of flash at offset @p address
 *        (little-endian 32-bit words). @since boot_port_espidf 1.0.0
 */
uint32_t embrLiteChipCrc(uint32_t address, uint32_t len);

/** @brief The portable option-byte report. @since boot_port_espidf 1.0.0 */
uint32_t embrLiteChipOptionBytes(void);

/** @brief Resets the chip (software reset); does not return. @since boot_port_espidf 1.0.0 */
_Noreturn void embrLiteChipReset(void);

/** @brief Starts the millisecond clock (call first in the bootloader). @since boot_port_espidf 1.0.0 */
void embrLiteClockStartAtReset(void);

/** @brief Checks the CPU clock against @p pClock (ESP-IDF set it). @since boot_port_espidf 1.0.0 */
bool embrLiteClockInit(const embrLiteClock_t *pClock);

/** @brief Milliseconds since an arbitrary start (wraps). @since boot_port_espidf 1.0.0 */
uint32_t embrLiteClockNowMs(void);

/** @brief Busy-waits @p ms milliseconds. @since boot_port_espidf 1.0.0 */
void embrLiteClockDelayMs(uint32_t ms);

/** @brief Makes the button's pad an input with its pull. @since boot_port_espidf 1.0.0 */
void embrLiteButtonInit(const embrLiteButton_t *pBtn);

/** @brief Returns the button's pad to its reset state. @since boot_port_espidf 1.0.0 */
void embrLiteButtonRelease(const embrLiteButton_t *pBtn);

/** @brief True while the button is down. @since boot_port_espidf 1.0.0 */
bool embrLiteButtonDown(const embrLiteButton_t *pBtn);

/** @brief Starts USB CDC-ACM (apps only). @since boot_port_espidf 1.0.0 */
bool embrLiteUsbStart(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
);

/** @brief Reads up to @p maxLen received bytes. @since boot_port_espidf 1.0.0 */
size_t embrLiteUsbRead(uint8_t *pDst, size_t maxLen);

/** @brief Sends @p len bytes. @since boot_port_espidf 1.0.0 */
bool embrLiteUsbWrite(const uint8_t *pData, size_t len);

/** @brief Stops USB and leaves the bus. @since boot_port_espidf 1.0.0 */
void embrLiteUsbStop(void);

/** @brief True once after the host opened the port at 1200 baud. @since boot_port_espidf 1.0.0 */
bool embrLiteUsbTakeTouch(void);

#ifdef __cplusplus
}
#endif
