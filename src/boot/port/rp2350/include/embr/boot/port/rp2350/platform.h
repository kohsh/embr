/**
 * @file platform.h
 * @ingroup embr_boot_port_rp2350
 * @brief Minimal RP2350 chip, clock, button, and USB CDC primitives used by
 *        bootloader main loops and test apps.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/rp2350/types.h>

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
 * @since boot_port_rp2350 1.0.0
 */
#define EMBR_LITE_RESET_POWER    0x01UL
#define EMBR_LITE_RESET_PIN      0x02UL
#define EMBR_LITE_RESET_SOFTWARE 0x04UL
#define EMBR_LITE_RESET_WATCHDOG 0x08UL
#define EMBR_LITE_RESET_LOCKUP   0x10UL
/** @brief It was off, and a pin or the time woke it. @since boot_port_rp2350 1.1.0 */
#define EMBR_LITE_RESET_WAKE 0x20UL
/** @} */

/** @name Portable option-byte report bits matching bl_hal.h
 *  @{
 * @since boot_port_rp2350 1.0.0
 */
#define EMBR_LITE_OPT_PORTABLE_PROT (1UL << 24U)
#define EMBR_LITE_OPT_PORTABLE_BOR  (1UL << 25U)
/** @} */

/* ==== Public Function Declarations ======================================== */

/** @brief Starts the RP2350 watchdog with @p timeoutMs timeout. @since boot_port_rp2350 1.0.0 */
void embrLiteChipWatchdogStart(uint32_t timeoutMs);

/** @brief Feeds the RP2350 watchdog. @since boot_port_rp2350 1.0.0 */
void embrLiteChipWatchdogKick(void);

/** @brief Ensures the vector/trap table points to @p flashBase. @since boot_port_rp2350 1.0.0 */
void embrLiteChipVectorsToRam(uint32_t flashBase);

/** @brief Reads and clears latched reset-cause flags into `EMBR_LITE_RESET_*`. @since boot_port_rp2350 1.0.0 */
uint32_t embrLiteChipTakeResetCause(void);

/** @brief The word that embrLiteChipKeepWord() has written. @since boot_port_rp2350 1.1.0 */
uint32_t embrLiteChipKeptWord(void);

/**
 * @brief Keeps @p word while the chip is off, where `embr/hal/retained.h` leaves it alone.
 * @since boot_port_rp2350 1.1.0
 */
void embrLiteChipKeepWord(uint32_t word);

/** @brief Reads the 64-bit QSPI flash unique ID and expands to 12 bytes (`uidOut`). @since boot_port_rp2350 1.0.0 */
void embrLiteChipUid(uint8_t uidOut[12]);

/** @brief Computes CRC-32/MPEG-2 over @p len bytes at XIP @p address. @since boot_port_rp2350 1.0.0 */
uint32_t embrLiteChipCrc(uint32_t address, uint32_t len);

/** @brief Returns portable option-byte summary flags for `INFO`. @since boot_port_rp2350 1.0.0 */
uint32_t embrLiteChipOptionBytes(void);

/** @brief Jumps to the validated app body at @p appBase / @p sp / @p entry. @since boot_port_rp2350 1.0.0 */
_Noreturn void embrLiteChipJump(uint32_t appBase, uint32_t sp, uint32_t entry);

/** @brief Software-resets the RP2350. @since boot_port_rp2350 1.0.0 */
_Noreturn void embrLiteChipReset(void);

/** @brief Prepares the reset-clock timebase (no-op on RP2350). @since boot_port_rp2350 1.0.0 */
void embrLiteClockStartAtReset(void);

/** @brief Initializes RP2350 system clocks for update mode. @since boot_port_rp2350 1.0.0 */
bool embrLiteClockInit(const embrLiteClock_t *pClock);

/** @brief Milliseconds elapsed since boot. @since boot_port_rp2350 1.0.0 */
uint32_t embrLiteClockNowMs(void);

/** @brief Blocking millisecond delay. @since boot_port_rp2350 1.0.0 */
void embrLiteClockDelayMs(uint32_t ms);

/** @brief Configures the update/consent button GPIO. @since boot_port_rp2350 1.0.0 */
void embrLiteButtonInit(const embrLiteButton_t *pBtn);

/** @brief Releases the button GPIO before app handoff. @since boot_port_rp2350 1.0.0 */
void embrLiteButtonRelease(const embrLiteButton_t *pBtn);

/** @brief True while the update button is pressed. @since boot_port_rp2350 1.0.0 */
bool embrLiteButtonDown(const embrLiteButton_t *pBtn);

/** @brief Starts the RP2350 USB CDC-ACM device stack. @since boot_port_rp2350 1.0.0 */
bool embrLiteUsbStart(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
);

/** @brief Reads up to @p maxLen received CDC bytes. @since boot_port_rp2350 1.0.0 */
size_t embrLiteUsbRead(uint8_t *pDst, size_t maxLen);

/** @brief Writes @p len bytes to the CDC host. @since boot_port_rp2350 1.0.0 */
bool embrLiteUsbWrite(const uint8_t *pData, size_t len);

/** @brief Detaches the USB pull-up and stops the controller. @since boot_port_rp2350 1.0.0 */
void embrLiteUsbStop(void);

/** @brief Returns and clears the 1200-baud DTR-drop touch flag. @since boot_port_rp2350 1.0.0 */
bool embrLiteUsbTakeTouch(void);

#ifdef __cplusplus
}
#endif
