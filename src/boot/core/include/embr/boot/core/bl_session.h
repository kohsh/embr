/**
 * @file bl_session.h
 * @ingroup embr_boot_core
 * @brief Update mode: answers the host's requests, runs uploads (consent,
 *        erase, writes, the final check) and says when to reset.
 *
 * The platform feeds received bytes to embrBootSessionFeed() and calls
 * embrBootSessionPoll() from its main loop. Long work (erases, the blank
 * check, the consent wait) advances a step per poll, so `GET_INFO` and
 * `STATUS` keep answering. See `docs/design/embr_boot_design.md` §4.5.
 */
#pragma once

/* ==== Library Includes ==================================================== */

#include <embr/boot/contract/mailbox.h>
#include <embr/boot/core/bl_boot.h>
#include <embr/boot/core/bl_hal.h>
#include <embr/boot/image/image_header.h>
#include <embr/boot/protocol/bl_frame.h>

/* ==== Standard Library Includes =========================================== */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Types =============================================================== */

/** @brief What the platform should do after a poll. @since boot_core 1.0.0 */
typedef enum embrBootSessionAction
{
    /** @brief Keep polling. */
    EMBR_BOOT_SESSION_CONTINUE = 0,
    /**
     * @brief Let the last response drain, then reset the chip. The mailbox
     *        already says whether to stay in the bootloader.
     */
    EMBR_BOOT_SESSION_RESET = 1,
} embrBootSessionAction_t;

/** @brief Internal steps of BEGIN's erase sequence. @since boot_core 2.0.0 */
typedef enum embrBootEraseStep
{
    EMBR_BOOT_STEP_ZERO_MAGIC = 0,
    EMBR_BOOT_STEP_ERASE_STATE_START,
    EMBR_BOOT_STEP_ERASE_STATE_WAIT,
    EMBR_BOOT_STEP_ERASE_START,
    EMBR_BOOT_STEP_ERASE_WAIT,
    EMBR_BOOT_STEP_BLANK_CHECK_STATE,
    EMBR_BOOT_STEP_BLANK_CHECK,
    EMBR_BOOT_STEP_WRITE_HEADER,
    EMBR_BOOT_STEP_MARK_OPEN,
} embrBootEraseStep_t;

/** @brief Update-mode state. Treat as opaque. @since boot_core 2.0.0 */
typedef struct embrBootSession
{
    const embrBootHal_t    *pHal;
    const embrBootConfig_t *pConfig;
    embrBootMailbox_t      *pMailbox;
    embrBootDecoder_t       decoder;
    uint8_t                 tx[EMBR_BOOT_MAX_ENCODED_FRAME];
    /** @brief The header of the upload in progress. */
    uint8_t header[EMBR_BOOT_IMAGE_HEADER_SIZE];

    embrBootState_t         state;
    embrBootEntryReason_t   reason;
    uint8_t                 appStatus;
    uint8_t                 uploadStatus;
    uint8_t                 lastError;
    embrBootSessionAction_t pendingAction;

    /** @brief The app was valid and confirmed at boot (for the idle timeout). */
    bool bAppConfirmedAtBoot;
    /** @brief A BEGIN has arrived (no idle timeout after one). */
    bool bBeginSeen;
    /** @brief The upload needs (or got) consent. */
    bool bNeedsConsent;
    /** @brief The button was down at the last poll (for press edges). */
    bool bButtonWasDown;
    /** @brief ABORT arrived during an erase. */
    bool bAbortPending;

    uint32_t            enteredMs;
    uint32_t            consentStartMs;
    embrBootEraseStep_t eraseStep;
    /** @brief Index into the layout's sectors of the sector being erased. */
    uint32_t eraseSector;
    /** @brief Index one past the last sector the body needs. */
    uint32_t eraseSectorEnd;
    /** @brief Next address to blank-check. */
    uint32_t blankCursor;
    /** @brief Staging buffer for flash programming granules up to 256 bytes. */
    uint8_t granuleBuf[256];
    /** @brief Base flash address of the currently staged granule. */
    uint32_t granuleBase;
    /** @brief Number of valid bytes buffered in @ref granuleBuf. */
    uint16_t granuleFill;
    /** @brief Bytes erased or written so far, for STATUS. */
    uint32_t progressDone;
    /** @brief Total for STATUS. */
    uint32_t progressTotal;
    /** @brief What the screen shows now. */
    embrBootView_t view;
} embrBootSession_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Starts update mode after the boot decision @p pBoot.
 * @param pSession The session to start.
 * @param pHal     The platform; must outlive the session.
 * @param pConfig  The configuration; must outlive the session.
 * @param pMailbox The mailbox, kept up to date and sealed.
 * @param pBoot    The boot decision that led here.
 * @since boot_core 1.0.0
 */
void embrBootSessionInit(
    embrBootSession_t          *pSession,
    const embrBootHal_t        *pHal,
    const embrBootConfig_t     *pConfig,
    embrBootMailbox_t          *pMailbox,
    const embrBootBootResult_t *pBoot
);

/**
 * @brief Feeds bytes received from the host; requests are answered at once.
 * @since boot_core 1.0.0
 */
void embrBootSessionFeed(
    embrBootSession_t *pSession,
    const uint8_t     *pData,
    size_t             len
);

/** @brief Advances long work and timeouts. @since boot_core 1.0.0 */
embrBootSessionAction_t embrBootSessionPoll(embrBootSession_t *pSession);

#ifdef __cplusplus
}
#endif
