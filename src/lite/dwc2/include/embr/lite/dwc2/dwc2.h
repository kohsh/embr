/**
 * @file dwc2.h
 * @ingroup embr_lite_dwc2
 * @brief Shared Synopsys DWC2 USB OTG device controller driver: both an
 *        @ref embr_hal `embrHalUsbPcdOps_t` adapter and a minimal
 *        polling/ISR CDC-ACM transport, with zero global state.
 *
 * @defgroup embr_lite_dwc2 Lite DWC2 USB Driver (C11)
 * @brief Register-level Synopsys DWC2 USB OTG device driver shared across
 *        STM32F4 and ESP-IDF targets.
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/usb_pcd.h>

/* ==== Standard Library Includes =========================================== */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/** @brief Maximum endpoints tracked by the DWC2 driver. @since lite_dwc2 1.0.0 */
#define EMBR_LITE_DWC2_MAX_EPS (8U)

/** @brief Receive ring capacity in bytes (power of two). @since lite_dwc2 1.0.0 */
#define EMBR_LITE_DWC2_CDC_RX_RING (512U)

/* ==== Types =============================================================== */

/**
 * @brief Hardware instance configuration for a Synopsys DWC2 USB OTG core.
 * @since lite_dwc2 1.0.0
 */
typedef struct embrLiteDwc2Config
{
    /** @brief Register base address of the DWC2 OTG core. */
    uintptr_t baseAddr;
    /** @brief Shared receive FIFO size in 32-bit words. */
    uint16_t rxFifoWords;
    /** @brief TX FIFO sizes in 32-bit words for endpoints 0..3. */
    uint16_t txFifoWords[4];
    /** @brief True for embedded full-speed PHY; false for external/UTMI. */
    bool bInternalPhy;
    /** @brief True on a High-Speed OTG core (always run at full speed). */
    bool bHighSpeedCore;
    /** @brief Number of device endpoints supported by this core (4..8). */
    uint8_t epCount;
    /** @brief Core-specific `GCCFG` register value (0 if unused). */
    uint32_t gccfgValue;
    /** @brief USB turnaround time `GUSBCFG.TRDT` (0 = default `6`). */
    uint8_t trdt;
} embrLiteDwc2Config_t;

/**
 * @brief USB identity strings and IDs for the minimal CDC-ACM transport.
 * @since lite_dwc2 1.0.0
 */
typedef struct embrLiteDwc2Identity
{
    /** @brief USB `idVendor`. */
    uint16_t vid;
    /** @brief USB `idProduct`. */
    uint16_t pid;
    /** @brief USB `bcdDevice`. */
    uint16_t bcdDevice;
    /** @brief Manufacturer ASCII string (max 31 chars). */
    const char *pManufacturer;
    /** @brief Product ASCII string (max 31 chars). */
    const char *pProduct;
    /** @brief Prefix prepended to 12 hex digits of chip UID (max 19 chars). */
    const char *pSerialPrefix;
} embrLiteDwc2Identity_t;

/**
 * @brief Optional platform hooks for timing, IRQ masking, UID, and MMIO.
 *        All function pointers are optional (`NULL` uses direct MMIO / defaults).
 * @since lite_dwc2 1.0.0
 */
typedef struct embrLiteDwc2Platform
{
    /** @brief Opaque caller context passed to every hook. */
    void *pCtx;
    /** @brief Monotonic millisecond counter (for TX timeout). */
    uint32_t (*nowMs)(void *pCtx);
    /** @brief Blocking millisecond delay (for mode-change / soft-disconnect). */
    void (*delayMs)(void *pCtx, uint32_t ms);
    /** @brief Enables or disables the USB peripheral IRQ. */
    void (*irqEnable)(void *pCtx, bool bEnable);
    /** @brief Reads the 96-bit chip unique ID into @p uidOut. */
    void (*getUid)(void *pCtx, uint32_t uidOut[3]);
    /** @brief Optional 32-bit MMIO read hook (`NULL` = direct volatile load). */
    uint32_t (*regRead)(void *pCtx, uintptr_t addr);
    /** @brief Optional 32-bit MMIO write hook (`NULL` = direct volatile store). */
    void (*regWrite)(void *pCtx, uintptr_t addr, uint32_t value);
} embrLiteDwc2Platform_t;

/**
 * @brief Endpoint 0 control transfer state for the minimal CDC-ACM transport.
 * @since lite_dwc2 1.0.0
 */
typedef enum embrLiteDwc2CdcEp0State
{
    EMBR_LITE_DWC2_EP0_IDLE = 0,
    EMBR_LITE_DWC2_EP0_DATA_IN,
    EMBR_LITE_DWC2_EP0_DATA_OUT,
    EMBR_LITE_DWC2_EP0_STATUS_IN,
    EMBR_LITE_DWC2_EP0_STATUS_OUT,
} embrLiteDwc2CdcEp0State_t;

/**
 * @brief Caller-owned state for the minimal polling/ISR CDC-ACM transport.
 * @since lite_dwc2 1.0.0
 */
typedef struct embrLiteDwc2Cdc
{
    embrLiteDwc2Config_t      cfg;
    embrLiteDwc2Identity_t    identity;
    embrLiteDwc2Platform_t    platform;
    uint8_t                   deviceDesc[18];
    uint8_t                   setup[8];
    uint8_t                   ep0Buf[64];
    const uint8_t            *pEp0Tx;
    uint16_t                  ep0TxLeft;
    bool                      bEp0Zlp;
    embrLiteDwc2CdcEp0State_t ep0State;
    uint8_t                   lineCoding[7];
    uint8_t                   rx[EMBR_LITE_DWC2_CDC_RX_RING];
    volatile uint16_t         rxHead;
    volatile uint16_t         rxTail;
    volatile bool             bStarted;
    volatile bool             bConfigured;
    volatile bool             bSuspended;
    volatile bool             bDtr;
    volatile bool             bTouch;
    volatile bool             bTxBusy;
    volatile bool             bOutPaused;
} embrLiteDwc2Cdc_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Initializes a caller-owned #embrHalUsbPcdObj_t backed by the DWC2
 *        register driver.
 * @since lite_dwc2 1.0.0
 */
bool embrLiteDwc2PcdInit(
    embrHalUsbPcdObj_t           *pObj,
    const embrHalUsbPcdConfig_t  *pPcdCfg,
    const embrLiteDwc2Config_t   *pDwcCfg,
    const embrLiteDwc2Platform_t *pPlatform
);

/**
 * @brief Dispatches the DWC2 USB interrupt for an #embrHalUsbPcdObj_t
 *        initialized with embrLiteDwc2PcdInit().
 * @since lite_dwc2 1.0.0
 */
void embrLiteDwc2PcdIrqHandler(embrHalUsbPcdObj_t *pObj);

/**
 * @brief Starts the minimal CDC-ACM transport on @p pDev.
 * @since lite_dwc2 1.0.0
 */
bool embrLiteDwc2CdcStart(
    embrLiteDwc2Cdc_t            *pDev,
    const embrLiteDwc2Config_t   *pCfg,
    const embrLiteDwc2Identity_t *pIdentity,
    const embrLiteDwc2Platform_t *pPlatform
);

/**
 * @brief Dispatches the DWC2 USB interrupt for @p pDev.
 * @since lite_dwc2 1.0.0
 */
void embrLiteDwc2CdcIrqHandler(embrLiteDwc2Cdc_t *pDev);

/**
 * @brief Reads up to @p maxLen received bytes from @p pDev.
 * @since lite_dwc2 1.0.0
 */
size_t
embrLiteDwc2CdcRead(embrLiteDwc2Cdc_t *pDev, uint8_t *pDst, size_t maxLen);

/**
 * @brief Transmits @p len bytes on the bulk IN endpoint; false on timeout or
 *        when stopped / not configured / suspended.
 * @since lite_dwc2 1.0.0
 */
bool
embrLiteDwc2CdcWrite(embrLiteDwc2Cdc_t *pDev, const uint8_t *pData, size_t len);

/**
 * @brief Returns the host-configured CDC line-coding baud rate (default 115200).
 * @since lite_dwc2 1.0.0
 */
uint32_t embrLiteDwc2CdcBaud(const embrLiteDwc2Cdc_t *pDev);

/**
 * @brief Returns true while the port is started and DTR is asserted.
 * @since lite_dwc2 1.0.0
 */
bool embrLiteDwc2CdcDtr(const embrLiteDwc2Cdc_t *pDev);

/**
 * @brief Atomically takes the 1200-baud DTR-drop touch flag.
 * @since lite_dwc2 1.0.0
 */
bool embrLiteDwc2CdcTakeTouch(embrLiteDwc2Cdc_t *pDev);

/**
 * @brief Soft-disconnects and disables the DWC2 core on @p pDev. Its interrupt
 *        stays off until the next start; what was received can still be read.
 * @since lite_dwc2 1.0.0
 */
void embrLiteDwc2CdcStop(embrLiteDwc2Cdc_t *pDev);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_lite_dwc2 */
