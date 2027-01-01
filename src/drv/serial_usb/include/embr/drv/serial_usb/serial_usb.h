/**
 * @file serial_usb.h
 * @brief Portable zero-allocation USB 2.0 Full-Speed CDC-ACM (Virtual COM Port)
 *        driver.
 *
 * Implements USB EP0 enumeration, CDC-ACM class requests (including DTR
 * lifecycle detection), lock-free Bulk OUT RX ring buffer, and Bulk IN framing
 * with 64-byte ZLP termination. Operates strictly on a caller-owned
 * `embrDrvSerialUsbDev_t` instance passed by pointer, interacting with USB
 * controller silicon via @ref embr_hal and OS primitives via
 * @ref embr_os.
 *
 * @defgroup embr_drv_serial_usb Driver: Serial over USB CDC (C11)
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/usb_pcd.h>
#include <embr/os/mutex.h>
#include <embr/os/semaphore.h>
#include <embr/os/task.h>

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
 * @brief USB CDC RX ring-buffer capacity in bytes (power of two).
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_RX_RING_SIZE (2048U)

/**
 * @brief USB CDC TX staging buffer capacity in bytes.
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_TX_BUF_SIZE (320U)

/**
 * @brief Longest accepted `embrDrvSerialUsbConfig_t::pSerialPrefix` in characters
 *        (excluding the NUL terminator).
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_SERIAL_PREFIX_MAX_LEN (19U)

/**
 * @brief USB 2.0 Full-Speed Bulk CDC data packet size.
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT (64U)

/** @name USB CDC Lifecycle Event Flags
 * Bitmask flags returned by `embrDrvSerialUsbTakeEvents()`.
 * @{ */
/**
 * @brief Host completed USB SetConfiguration(1).
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_EVENT_CONFIGURED ((uint32_t)(1U << 0U))
/**
 * @brief USB reset, unconfigured, suspended, or unplugged.
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_EVENT_DISCONNECTED ((uint32_t)(1U << 1U))
/**
 * @brief Host asserted CDC DTR (opened Virtual COM Port).
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_EVENT_DTR_ASSERTED ((uint32_t)(1U << 2U))
/**
 * @brief Host deasserted CDC DTR (closed port or terminated).
 * @since drv_serial_usb 1.0.0
 */
#define EMBR_DRV_SERIAL_USB_EVENT_DTR_DROPPED ((uint32_t)(1U << 3U))
/** @} */

/* ==== Types =============================================================== */

/**
 * @brief Internal EP0 control-transfer state machine phases.
 * @since drv_serial_usb 1.0.0
 */
typedef enum embrDrvSerialUsbEp0State
{
    EMBR_DRV_SERIAL_USB_EP0_IDLE = 0,
    EMBR_DRV_SERIAL_USB_EP0_DATA_IN,
    EMBR_DRV_SERIAL_USB_EP0_DATA_OUT_LINE_CODING,
    EMBR_DRV_SERIAL_USB_EP0_STATUS_IN,
    EMBR_DRV_SERIAL_USB_EP0_STATUS_OUT,
} embrDrvSerialUsbEp0State_t;

/**
 * @brief Configuration passed to `embrDrvSerialUsbInit()`.
 * @since drv_serial_usb 1.0.0
 */
typedef struct embrDrvSerialUsbConfig
{
    /** @brief Hardware USB PCD config (used when `pcd.pOps == NULL`). */
    const embrHalUsbPcdConfig_t *pPcdCfg;
    /** @brief Optional pre-bound USB PCD interface (for host mocks). */
    embrHalUsbPcd_t pcd;
    /** @brief The task to signal on received data and link events; NULL for none. */
    embrOsTaskRef_t rxTask;
    /** @brief The signal it gets, for embrOsTaskWaitSignal(). */
    uint32_t rxSignal;
    /** @brief USB Vendor ID (`idVendor` in device descriptor). */
    uint16_t vid;
    /** @brief USB Product ID (`idProduct` in device descriptor). */
    uint16_t pid;
    /** @brief Required USB iManufacturer string (non-NULL, non-empty). */
    const char *pManufacturer;
    /** @brief Required USB iProduct string (non-NULL, non-empty). */
    const char *pProduct;
    /**
     * @brief Required serial-number prefix (non-NULL, 1 to
     *        `EMBR_DRV_SERIAL_USB_SERIAL_PREFIX_MAX_LEN` chars).
     *
     * Prepended verbatim to the 12-hex-digit device UID to form the
     * iSerialNumber string, so include any separator here (e.g. `"ABC-"`).
     */
    const char *pSerialPrefix;
} embrDrvSerialUsbConfig_t;

/**
 * @brief Per-instance USB CDC-ACM device owning its USB PCD HAL object.
 * @since drv_serial_usb 1.0.0
 */
typedef struct embrDrvSerialUsbDev
{
    /** @brief Owned USB PCD HAL object. */
    embrHalUsbPcdObj_t pcd;
    embrOsSemaphore_t  txDone;
    embrOsMutexObj_t   txMutex;
    embrOsSpinLock_t   rxLock; /**< Around the next two. */
    embrOsTaskRef_t    rxTask;
    uint32_t           rxSignal;
    uint8_t            deviceDesc[18];
    const char        *pManufacturer;
    const char        *pProduct;
    const char        *pSerialPrefix;

    volatile bool bUsbPresent;
    volatile bool bUsbConfigured;
    volatile bool bUsbDtr;
    /* Bus suspended (host asleep or idle): configuration and DTR are kept,
     * as USB requires, but nothing is sent until it resumes. */
    volatile bool     bUsbSuspended;
    volatile uint32_t usbEvents;

    embrDrvSerialUsbEp0State_t ep0State;
    uint8_t                    ep0Buf[128];
    uint16_t                   ep0Offset;
    uint16_t                   ep0Remain;
    bool                       bEp0NeedsZlp;

    uint8_t lineCoding[7];
    uint8_t lineCodingRx[8];

    uint8_t           ep1OutBuf[EMBR_DRV_SERIAL_USB_CDC_DATA_MAX_PKT];
    uint8_t           rxRing[EMBR_DRV_SERIAL_USB_RX_RING_SIZE];
    volatile uint32_t rxHead;
    volatile uint32_t rxTail;

    uint8_t       txBuf[EMBR_DRV_SERIAL_USB_TX_BUF_SIZE];
    volatile bool bTxBusy;
    volatile bool bTxNeedsZlp;
    volatile bool bTxSent; /**< The host has taken the last packet. */
} embrDrvSerialUsbDev_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Probes USB PCD silicon presence, initializes device state, and starts
 *        USB pull-up.
 * @param pDev USB CDC device instance pointer.
 * @param pCfg PCD HAL, OS, RTOS handles, and string descriptor configuration.
 * @return true if USB silicon is present and started cleanly.
 * @since drv_serial_usb 1.0.0
 */
bool embrDrvSerialUsbInit(
    embrDrvSerialUsbDev_t          *pDev,
    const embrDrvSerialUsbConfig_t *pCfg
);

/**
 * @brief Updates the opaque task handle notified upon incoming USB CDC RX bytes
 *        or link events.
 * @since drv_serial_usb 1.0.0
 */
void embrDrvSerialUsbSetRxTask(
    embrDrvSerialUsbDev_t *pDev,
    embrOsTaskRef_t        rxTask,
    uint32_t               rxSignal
);

/**
 * @brief Returns true when USB device hardware is present (false on emulators
 *        lacking USB silicon).
 * @since drv_serial_usb 1.0.0
 */
bool embrDrvSerialUsbIsPresent(const embrDrvSerialUsbDev_t *pDev);

/**
 * @brief Returns true once the USB host has enumerated and configured the CDC
 *        interface.
 * @since drv_serial_usb 1.0.0
 */
bool embrDrvSerialUsbIsReady(const embrDrvSerialUsbDev_t *pDev);

/**
 * @brief Returns true when the host has both configured the CDC interface and
 *        asserted DTR.
 * @since drv_serial_usb 1.0.0
 */
bool embrDrvSerialUsbIsDtrActive(const embrDrvSerialUsbDev_t *pDev);

/**
 * @brief The baud rate in the host's last CDC SET_LINE_CODING (115200 until
 *        it sends one). A port closed (DTR dropped) at 1200 baud is the
 *        "1200-baud touch" that asks a device for its bootloader.
 * @since drv_serial_usb 1.1.0
 */
uint32_t embrDrvSerialUsbLineCodingBaud(const embrDrvSerialUsbDev_t *pDev);

/**
 * @brief Atomically reads and clears latched `EMBR_DRV_SERIAL_USB_EVENT_*` lifecycle flags.
 * @since drv_serial_usb 1.0.0
 */
uint32_t embrDrvSerialUsbTakeEvents(embrDrvSerialUsbDev_t *pDev);

/**
 * @brief Non-blocking read of up to @p maxLen bytes from the USB CDC RX ring
 *        buffer.
 * @since drv_serial_usb 1.0.0
 */
size_t
embrDrvSerialUsbRead(embrDrvSerialUsbDev_t *pDev, uint8_t *pDst, size_t maxLen);

/**
 * @brief Thread-safe blocking USB Bulk IN write of one encoded frame (with
 *        automatic ZLP).
 * @return true once the host has taken all of it; false if it hasn't in time,
 *         or if a bus reset, a suspend or an unplug discarded it.
 * @since drv_serial_usb 1.0.0
 */
bool embrDrvSerialUsbWrite(
    embrDrvSerialUsbDev_t *pDev,
    const uint8_t         *pData,
    size_t                 len
);

/** @name USB PCD ISR Event Hooks
 * Invoked by the platform USB PCD HAL with the corresponding
 * `embrDrvSerialUsbDev_t *` instance.
 * @{
 * @since drv_serial_usb 1.0.0
 */
void embrDrvSerialUsbOnResetIsr(embrDrvSerialUsbDev_t *pDev);
void embrDrvSerialUsbOnDisconnectIsr(embrDrvSerialUsbDev_t *pDev);
void embrDrvSerialUsbOnSuspendIsr(embrDrvSerialUsbDev_t *pDev);
void embrDrvSerialUsbOnResumeIsr(embrDrvSerialUsbDev_t *pDev);
void
embrDrvSerialUsbOnSetupIsr(embrDrvSerialUsbDev_t *pDev, const uint8_t setup[8]);
void embrDrvSerialUsbOnDataInIsr(embrDrvSerialUsbDev_t *pDev, uint8_t epNum);
void embrDrvSerialUsbOnDataOutIsr(embrDrvSerialUsbDev_t *pDev, uint8_t epNum);

/**
 * @brief Dispatches the owned USB hardware interrupt for @p pDev.
 * @since drv_serial_usb 1.0.0
 */
void embrDrvSerialUsbIrqHandler(embrDrvSerialUsbDev_t *pDev);
/** @} */

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_drv_serial_usb */
