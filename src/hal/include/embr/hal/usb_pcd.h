/**
 * @file usb_pcd.h
 * @brief Portable USB Peripheral Controller Driver (PCD) HAL interface and
 *        factory.
 *
 * @addtogroup embr_hal
 * @{
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/gpio.h>

/* ==== Standard Library Includes =========================================== */
#ifndef __cplusplus
#include <stdalign.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/* ==== Defines ============================================================= */

/**
 * @brief Opaque byte storage size for one concrete platform USB PCD instance.
 * @since hal 1.0.0
 */
#define EMBR_HAL_USB_PCD_STORAGE_SIZE (1536U)

/* ==== Types =============================================================== */

/**
 * @brief Portable USB endpoint transfer types matching USB 2.0 `bmAttributes`
 *        values.
 * @since hal 1.0.0
 */
typedef enum embrHalUsbEpType
{
    /** Control endpoint (EP0). */
    EMBR_HAL_USB_EP_TYPE_CTRL = 0U,
    /** Isochronous endpoint. */
    EMBR_HAL_USB_EP_TYPE_ISOC = 1U,
    /** Bulk data endpoint. */
    EMBR_HAL_USB_EP_TYPE_BULK = 2U,
    /** Interrupt notification endpoint. */
    EMBR_HAL_USB_EP_TYPE_INTR = 3U,
} embrHalUsbEpType_t;

/**
 * @brief Event callback table dispatched from USB controller ISR context.
 * @since hal 1.0.0
 */
typedef struct embrHalUsbPcdCallbacks
{
    void (*onReset)(void *pCtx);
    void (*onDisconnect)(void *pCtx);
    void (*onSuspend)(void *pCtx);
    void (*onResume)(void *pCtx);
    void (*onSetup)(void *pCtx, const uint8_t setup[8]);
    void (*onDataIn)(void *pCtx, uint8_t epNum);
    void (*onDataOut)(void *pCtx, uint8_t epNum);
} embrHalUsbPcdCallbacks_t;

/**
 * @brief Operations table for a USB full-speed device peripheral controller.
 * @since hal 1.0.0
 */
typedef struct embrHalUsbPcdOps
{
    bool (*isHwPresent)(void *pCtx);
    bool (*start)(void *pCtx);
    void (*setAddress)(void *pCtx, uint8_t address);
    void (*epOpen)(
        void              *pCtx,
        uint8_t            epAddr,
        uint16_t           maxPkt,
        embrHalUsbEpType_t epType
    );
    void (*epClose)(void *pCtx, uint8_t epAddr);
    void (*epFlush)(void *pCtx, uint8_t epAddr);
    void (*epSetStall)(void *pCtx, uint8_t epAddr);
    void (*epClrStall)(void *pCtx, uint8_t epAddr);
    bool (*epTransmit)(
        void          *pCtx,
        uint8_t        epAddr,
        const uint8_t *pBuf,
        uint32_t       len
    );
    bool (*epReceive)(void *pCtx, uint8_t epAddr, uint8_t *pBuf, uint32_t len);
    uint32_t (*epGetRxCount)(void *pCtx, uint8_t epAddr);
    void (*getDeviceUid)(void *pCtx, uint32_t uidOut[3]);
} embrHalUsbPcdOps_t;

/**
 * @brief Bound USB PCD interface (vtable + backend context pointer).
 * @since hal 1.0.0
 */
typedef struct embrHalUsbPcd
{
    /** Operations vtable. */
    const embrHalUsbPcdOps_t *pOps;
    /** Concrete HAL instance pointer. */
    void *pCtx;
} embrHalUsbPcd_t;

/**
 * @brief Caller-owned concrete USB PCD HAL object
 *        (interface + opaque storage).
 * @since hal 1.0.0
 */
typedef struct embrHalUsbPcdObj
{
    /** Bound polymorphic interface. */
    embrHalUsbPcd_t iface;
    /** Backend-private state. */
    alignas(8) uint8_t storage[EMBR_HAL_USB_PCD_STORAGE_SIZE];
} embrHalUsbPcdObj_t;

/** @brief Portable USB device controller identifiers. @since hal 1.0.0 */
typedef enum embrHalUsbId
{
    EMBR_HAL_USB_OTG_FS = 0U,
    /** STM32 FS PMA device controller. @since hal 2.0.0 */
    EMBR_HAL_USB_FS_PMA,
    /** RP2350 DPRAM USB device controller. @since hal 2.0.0 */
    EMBR_HAL_USB_RP2350,
    /** DWC2 OTG HS core running in FS mode. @since hal 2.0.0 */
    EMBR_HAL_USB_OTG_HS_FS,
} embrHalUsbId_t;

/**
 * @brief Platform-neutral configuration for a USB device controller instance.
 * @since hal 1.0.0
 */
typedef struct embrHalUsbPcdConfig
{
    embrHalUsbId_t                  usb;
    embrHalGpioAfPin_t              pinDm;
    embrHalGpioAfPin_t              pinDp;
    uint32_t                        irqPrio;
    const embrHalUsbPcdCallbacks_t *pCallbacks;
    void                           *pCbCtx;
} embrHalUsbPcdConfig_t;

/* ==== Public Function Declarations ======================================== */

/**
 * @brief Factory binding USB controller config inside @p pObj via
 *        `EMBR_HAL_BACKEND`.
 * @since hal 1.0.0
 */
bool embrHalUsbPcdCreate(
    embrHalUsbPcdObj_t          *pObj,
    const embrHalUsbPcdConfig_t *pCfg
);

/**
 * @brief Dispatches the USB controller interrupt for @p pObj.
 * @since hal 1.0.0
 */
void embrHalUsbPcdIrqHandler(embrHalUsbPcdObj_t *pObj);

#ifdef __cplusplus
}
#endif

/** @} */ /* end of embr_hal */
