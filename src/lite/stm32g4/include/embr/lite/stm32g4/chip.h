/**
 * @file chip.h
 * @ingroup embr_lite_stm32g4
 * @brief The STM32G4 itself: reset causes, the unique ID, the CRC unit, the
 *        watchdog, option bytes, the vector table, resets and the jump to an
 *        app. Nothing here depends on the board.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Reset cause: power-on or brown-out. @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_RESET_POWER 0x01UL
/** @brief Reset cause: the reset pin. @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_RESET_PIN 0x02UL
/** @brief Reset cause: software (SYSRESETREQ). @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_RESET_SOFTWARE 0x04UL
/** @brief Reset cause: a watchdog. @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_RESET_WATCHDOG 0x08UL
/** @brief Reset cause: it was off (Standby), and a pin or the time woke it. @since lite_stm32g4 1.1.0 */
#define EMBR_LITE_RESET_WAKE 0x20UL

/**
 * @brief Option-byte report: write-protected sectors field.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_OPT_WRP_MASK 0xFFUL
/**
 * @brief Option-byte report: raw BOR_LEV field position.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_OPT_BOR_SHIFT 8U
/**
 * @brief Option-byte report: raw BOR_LEV field mask.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_OPT_BOR_MASK 0x3UL
/** @brief Option-byte report: RDP byte position. @since lite_stm32g4 1.0.0 */
#define EMBR_LITE_OPT_RDP_SHIFT 16U
/**
 * @brief Portable option-byte report bit: bootloader flash write protection active.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_OPT_PORTABLE_PROT (1UL << 24U)
/**
 * @brief Portable option-byte report bit: brown-out level >= 3 active.
 * @since lite_stm32g4 1.0.0
 */
#define EMBR_LITE_OPT_PORTABLE_BOR (1UL << 25U)

/* ==== Public Function Declarations ======================================== */

/**
 * @brief The reset causes since the last call (EMBR_LITE_RESET_*), clearing the flags.
 * @since lite_stm32g4 1.0.0
 */
uint32_t embrLiteChipTakeResetCause(void);

/**
 * @brief The word that embrLiteChipKeepWord() has written; 0 after a loss of power.
 * @since lite_stm32g4 1.1.0
 */
uint32_t embrLiteChipKeptWord(void);

/**
 * @brief Keeps @p word through resets and while the chip is off, in the last backup register,
 *        which `embr/hal/retained.h` leaves alone.
 * @since lite_stm32g4 1.1.0
 */
void embrLiteChipKeepWord(uint32_t word);

/** @brief Copies the 96-bit unique device ID. @since lite_stm32g4 1.0.0 */
void embrLiteChipUid(uint8_t uid[12]);

/**
 * @brief The CRC unit's CRC-32/MPEG-2 over @p len bytes (whole words) at
 *        @p address, feeding the watchdog as it goes.
 * @since lite_stm32g4 1.0.0
 */
uint32_t embrLiteChipCrc(uint32_t address, uint32_t len);

/**
 * @brief Starts the independent watchdog (about @p timeoutMs, up to 8 s).
 * @since lite_stm32g4 1.0.0
 */
void embrLiteChipWatchdogStart(uint32_t timeoutMs);

/**
 * @brief Feeds the watchdog (harmless if it isn't running).
 * @since lite_stm32g4 1.0.0
 */
void embrLiteChipWatchdogKick(void);

/**
 * @brief The option-byte report (`EMBR_LITE_OPT_*`).
 * @since lite_stm32g4 1.0.0
 */
uint32_t embrLiteChipOptionBytes(void);

/**
 * @brief Copies the vector table at @p flashBase to RAM and points VTOR at
 *        it, so no interrupt fetches from flash during an erase.
 * @since lite_stm32g4 1.0.0
 */
void embrLiteChipVectorsToRam(uint32_t flashBase);

/** @brief Resets the chip (SYSRESETREQ). @since lite_stm32g4 1.0.0 */
_Noreturn void embrLiteChipReset(void);

/**
 * @brief Starts the app: interrupts off and cleared, VTOR at
 *        @p vectorTable, the stack at @p sp, then @p entry.
 * @since lite_stm32g4 1.0.0
 */
_Noreturn void
embrLiteChipJump(uint32_t vectorTable, uint32_t sp, uint32_t entry);

#ifdef __cplusplus
}
#endif
