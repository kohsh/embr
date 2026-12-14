/**
 * @file encoder.h
 * @brief Portable single-axis rotary encoder + debounced pushbutton driver.
 *
 * Each `embrDrvEncoderDev_t` instance represents one rotary encoder switch
 * (quadrature timer + pushbutton GPIO + semantic event mappings). Boards
 * instantiate as many `embrDrvEncoderDev_t` objects as needed inside their global
 * system object tree.
 *
 * @defgroup embr_drv_encoder Driver: Encoder (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>
#include <embr/hal/quad_timer.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Default quadrature counts per mechanical detent (4 for full-cycle EC11
 *        encoders).
 * @since drv_encoder 1.0.0
 */
#define EMBR_DRV_ENCODER_DEFAULT_COUNTS_PER_DETENT (4)

/**
 * @brief Default pushbutton debounce duration and long-press threshold in
 *        milliseconds.
 * @since drv_encoder 1.0.0
 */
#define EMBR_DRV_ENCODER_BTN_DEFAULT_DEBOUNCE_MS (20U)
/** @since drv_encoder 1.0.0 */
#define EMBR_DRV_ENCODER_BTN_DEFAULT_LONG_PRESS_MS (700U)

/* ==== Types =============================================================== */

/**
 * @brief Hardware-level events emitted by a rotary encoder switch.
 * @since drv_encoder 1.0.0
 */
typedef enum embrDrvEncoderEventKind
{
    /** @brief No event. */
    EMBR_DRV_ENCODER_EVENT_NONE = 0,
    /** @brief Detent rotation (signed step count in `delta`). */
    EMBR_DRV_ENCODER_EVENT_ROTATE,
    /** @brief Debounced short pushbutton press/release. */
    EMBR_DRV_ENCODER_EVENT_SHORT_PRESS,
    /** @brief Debounced pushbutton held past `longPressMs`. */
    EMBR_DRV_ENCODER_EVENT_LONG_PRESS,
} embrDrvEncoderEventKind_t;

/**
 * @brief Single event produced by `embrDrvEncoderPoll()`.
 * @since drv_encoder 1.0.0
 */
typedef struct embrDrvEncoderEvent
{
    /** @brief Event kind. */
    embrDrvEncoderEventKind_t kind;
    /** @brief Signed detent delta for `EMBR_DRV_ENCODER_EVENT_ROTATE`. */
    int16_t delta;
} embrDrvEncoderEvent_t;

/**
 * @brief Configuration for a single rotary encoder + pushbutton instance.
 * @since drv_encoder 1.0.0
 */
typedef struct embrDrvEncoderConfig
{
    /** @brief Hardware timer config (used when `timer.pOps == NULL`). */
    const embrHalQuadTimerConfig_t *pTimerCfg;
    /** @brief Optional hardware button GPIO config. */
    const embrHalGpioConfig_t *pButtonCfg;
    /** @brief Optional pre-bound timer interface (for host mocks). */
    embrHalQuadTimer_t timer;
    /** @brief Optional pre-bound button interface (for host mocks). */
    embrHalGpio_t button;
    /** @brief Quadrature counts per detent (0 -> default 4). */
    int32_t countsPerDetent;
    /** @brief Debounce interval in ms (0 -> default 20). */
    uint32_t debounceMs;
    /** @brief Long-press hold threshold in ms (0 -> default 700). */
    uint32_t longPressMs;
    /** @brief True for pull-up active-low switches. */
    bool bButtonActiveLow;
    /** @brief True to emit `EMBR_DRV_ENCODER_EVENT_LONG_PRESS`. */
    bool bEnableLongPress;
} embrDrvEncoderConfig_t;

/**
 * @brief Per-instance rotary encoder + debounced button device owning its HAL
 *        objects.
 * @since drv_encoder 1.0.0
 */
typedef struct embrDrvEncoderDev
{
    /** @brief Owned 16-bit quadrature timer HAL object. */
    embrHalQuadTimerObj_t timer;
    /** @brief Owned pushbutton GPIO HAL object. */
    embrHalGpioObj_t button;
    int32_t          countsPerDetent;
    uint32_t         debounceMs;
    uint32_t         longPressMs;
    bool             bButtonActiveLow;
    bool             bEnableLongPress;

    uint16_t lastCnt;
    int32_t  accum;

    bool     bRawPrev;
    bool     bStablePressed;
    bool     bLongFired;
    uint32_t debounceElapsedMs;
    uint32_t holdMs;
    bool     bInitialized;
} embrDrvEncoderDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes an encoder device, zeros its quadrature counter, and
 *        starts counting.
 * @param pDev Encoder device instance pointer.
 * @param pCfg Encoder HAL bindings and behavior configuration.
 * @return true on success.
 * @since drv_encoder 1.0.0
 */
bool embrDrvEncoderInit(
    embrDrvEncoderDev_t          *pDev,
    const embrDrvEncoderConfig_t *pCfg
);

/**
 * @brief Polls one encoder's quadrature axis and pushbutton, appending hardware
 *        events.
 *
 * @param pDev       Encoder device instance pointer.
 * @param dtMs       Elapsed milliseconds since previous poll.
 * @param pOutEvents Destination event array.
 * @param maxEvents  Capacity of @p pOutEvents.
 * @return Number of events written to @p pOutEvents.
 * @since drv_encoder 1.0.0
 */
size_t embrDrvEncoderPoll(
    embrDrvEncoderDev_t   *pDev,
    uint32_t               dtMs,
    embrDrvEncoderEvent_t *pOutEvents,
    size_t                 maxEvents
);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_encoder */
