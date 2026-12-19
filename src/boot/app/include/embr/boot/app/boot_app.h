/**
 * @file boot_app.h
 * @brief The app's side of the boot contract: watchdog check-ins,
 *        confirmation, the crash count, fault records, the request for
 *        update mode, and what the bootloader left for the app.
 *
 * Mechanisms only: the app chooses which tasks check in, when it is healthy
 * enough to confirm and when it clears its crashes. Every call is safe in an
 * app that isn't running under a bootloader (linked from the start of flash,
 * say): the module notices at embrBootAppInit() and then does nothing that
 * would touch the slot or the mailbox.
 *
 * @defgroup embr_boot_app Boot App (C11)
 * @brief The app's side of the boot contract, on a small platform port.
 */
#pragma once

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ==== Application Includes ================================================ */

#include <embr/boot/contract/info_block.h>
#include <embr/boot/contract/mailbox.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief The most tasks that can check in. @since boot_app 1.0.0 */
#define EMBR_BOOT_APP_MAX_TASKS 8U

/* ==== Types =============================================================== */

/**
 * @brief The platform under the app's side of the contract.
 * @since boot_app 2.0.0
 */
typedef struct embrBootAppPort
{
    /**
     * @brief Programs @p len bytes at @p address (aligned to
     *        `programGranuleBytes`); true on success.
     */
    bool (*pfnProgram)(
        void          *pCtx,
        uintptr_t      address,
        const uint8_t *pData,
        size_t         len
    );
    /**
     * @brief Reads @p len bytes from @p address (`NULL` = memory-mapped
     *        byte read); true on success.
     */
    bool (*pfnRead)(void *pCtx, uintptr_t address, uint8_t *pOut, size_t len);
    /** @brief Feeds the watchdog the bootloader started. */
    void (*pfnWatchdogKick)(void *pCtx);
    /** @brief Resets the chip; does not return. */
    void (*pfnReset)(void *pCtx);
    /** @brief The running vector table's address (VTOR). */
    uintptr_t (*pfnVectorTable)(void *pCtx);
    /**
     * @brief Optional hook called when confirming (e.g. OTA rollback cancel);
     *        may be `NULL`.
     */
    bool (*pfnOnConfirm)(void *pCtx);
    /** @brief Passed to each call. */
    void *pCtx;
} embrBootAppPort_t;

/**
 * @brief Where the bootloader's data is, and what the app checks in.
 * @since boot_app 2.0.0
 */
typedef struct embrBootAppConfig
{
    /** @brief The app slot (its image header). */
    const void *pSlot;
    /**
     * @brief Base address of the write-once state words (`0` =
     *        `pSlot + EMBR_BOOT_SLOT_OFF_STATE`).
     */
    uintptr_t stateAddress;
    /** @brief Byte stride between consecutive state words (`0` = 4). */
    uint16_t stateWordStride;
    /** @brief Minimum flash programming granule in bytes (`0` = 4, max 256). */
    uint16_t programGranuleBytes;
    /** @brief The bootloader's info block. */
    const embrBootInfoBlock_t *pInfoBlock;
    /** @brief The RAM mailbox (the top 64 bytes of SRAM). */
    embrBootMailbox_t *pMailbox;
    /** @brief Tasks that must check in before each watchdog feed (at most
     *         #EMBR_BOOT_APP_MAX_TASKS). */
    uint32_t taskCount;
    /** @brief The platform. */
    const embrBootAppPort_t *pPort;
} embrBootAppConfig_t;

/**
 * @brief The app's side of the contract; caller-owned, set up by
 *        embrBootAppInit().
 * @since boot_app 1.0.0
 */
typedef struct embrBootApp
{
    /** @brief The configuration. */
    embrBootAppConfig_t cfg;
    /** @brief True when running from the slot under a valid bootloader. */
    bool managed;
    /** @brief `EMBR_BOOT_RESET_*` from the mailbox at start-up. */
    uint32_t resetCause;
    /** @brief One flag per task, each written only by its task. */
    volatile uint8_t checkedIn[EMBR_BOOT_APP_MAX_TASKS];
} embrBootApp_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Sets up @p pApp from @p pCfg and reads what the bootloader left.
 *
 * The app is managed when its vector table is the slot's body and the info
 * block is valid. Unmanaged, the other calls do nothing (and report
 * nothing).
 * @return True when the app is managed.
 * @since boot_app 1.0.0
 */
bool embrBootAppInit(embrBootApp_t *pApp, const embrBootAppConfig_t *pCfg);

/** @brief True when running under a bootloader. @since boot_app 1.0.0 */
bool embrBootAppIsManaged(const embrBootApp_t *pApp);

/**
 * @brief The last reset's `EMBR_BOOT_RESET_*` bits, as the bootloader saw
 *        them (it clears the chip's own flags); 0 when unmanaged.
 * @since boot_app 1.0.0
 */
uint32_t embrBootAppResetCause(const embrBootApp_t *pApp);

/**
 * @brief The bootloader's info block (version, protocol, capabilities), or
 *        NULL when unmanaged.
 * @since boot_app 1.0.0
 */
const embrBootInfoBlock_t *embrBootAppInfo(const embrBootApp_t *pApp);

/**
 * @brief Task @p task (below embrBootAppConfig_t::taskCount) reports that it
 *        is running. Call it from each pass of the task's loop.
 * @since boot_app 1.0.0
 */
void embrBootAppCheckIn(embrBootApp_t *pApp, uint32_t task);

/**
 * @brief Feeds the watchdog if every task has checked in since the last
 *        feed, then starts a new round. Call it periodically, well inside
 *        the watchdog's timeout, from a task of the lowest priority.
 * @return True when it fed the watchdog.
 * @since boot_app 1.0.0
 */
bool embrBootAppService(embrBootApp_t *pApp);

/** @brief True when the slot's image is confirmed. @since boot_app 1.0.0 */
bool embrBootAppIsConfirmed(const embrBootApp_t *pApp);

/**
 * @brief Marks the running image good: programs the slot's `CONFIRMED` word
 *        (the app's one flash write) if unset, and clears the mailbox's
 *        first-boot request.
 * @return True when the image is confirmed.
 * @since boot_app 1.0.0
 */
bool embrBootAppConfirm(embrBootApp_t *pApp);

/**
 * @brief Clears the mailbox's crash count: the app has run long enough to
 *        count as recovered.
 * @since boot_app 1.0.0
 */
void embrBootAppClearCrashes(embrBootApp_t *pApp);

/**
 * @brief Records a fault (@p fault, such as the fault status) in the
 *        mailbox for the bootloader's crash count, then resets. Safe from a
 *        fault handler. Unmanaged, it only resets.
 * @since boot_app 1.0.0
 */
void embrBootAppFaultReset(embrBootApp_t *pApp, uint32_t fault);

/**
 * @brief Asks for update mode at the next boot (the 1200-baud touch), then
 *        resets. Unmanaged, it does nothing and returns.
 * @since boot_app 1.0.0
 */
void embrBootAppEnterBootloader(embrBootApp_t *pApp);

#ifdef __cplusplus
}
#endif
