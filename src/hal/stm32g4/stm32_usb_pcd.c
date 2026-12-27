/**
 * @file stm32_usb_pcd.c
 * @brief STM32G4 USB Full-Speed Device (PMA) PCD HAL implementation (opaque
 *        handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include <embr/hal/usb_pcd.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/* PMA buffer layout (1024 bytes total; BTABLE occupies 0x00..0x3F for 8 EPs). */
#define STM32_USB_PMA_EP0_OUT 0x0040U
#define STM32_USB_PMA_EP0_IN  0x0080U
#define STM32_USB_PMA_EP1_OUT 0x00C0U
#define STM32_USB_PMA_EP1_IN  0x0100U
#define STM32_USB_PMA_EP2_IN  0x0140U
#define STM32_USB_PMA_EP3_OUT 0x0180U
#define STM32_USB_PMA_EP3_IN  0x01C0U

/* ==== Internal Types ====================================================== */

typedef struct stm32UsbPcd
{
    PCD_HandleTypeDef     hpcd;
    embrHalUsbPcdConfig_t cfg;
    bool                  bStarted;
    bool                  bHoldsClocks; /**< The host expects it to answer. */
} stm32UsbPcd_t;

_Static_assert(
    sizeof(stm32UsbPcd_t) <= EMBR_HAL_USB_PCD_STORAGE_SIZE,
    "EMBR_HAL_USB_PCD_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32UsbPcd_t) <= 8U,
    "stm32UsbPcd_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalUsbPcdObj_t, storage) % 8U) == 0U,
    "embrHalUsbPcdObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool    s_isSupportedUsbId(embrHalUsbId_t id);
static uint8_t s_toStm32EpType(embrHalUsbEpType_t epType);
static bool    s_usbIsHwPresent(void *pCtx);
static bool    s_usbStart(void *pCtx);
static void    s_usbSetAddress(void *pCtx, uint8_t address);
static void    s_usbEpOpen(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    embrHalUsbEpType_t epType
);
static void s_usbEpClose(void *pCtx, uint8_t epAddr);
static void s_usbEpFlush(void *pCtx, uint8_t epAddr);
static void s_usbEpSetStall(void *pCtx, uint8_t epAddr);
static void s_usbEpClrStall(void *pCtx, uint8_t epAddr);
static bool
s_usbEpTransmit(void *pCtx, uint8_t epAddr, const uint8_t *pBuf, uint32_t len);
static bool
s_usbEpReceive(void *pCtx, uint8_t epAddr, uint8_t *pBuf, uint32_t len);
static uint32_t s_usbEpGetRxCount(void *pCtx, uint8_t epAddr);
static void     s_usbGetDeviceUid(void *pCtx, uint32_t uidOut[3]);
static void     s_usbResetCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbDisconnectCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbSuspendCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbResumeCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbSetupStageCb(PCD_HandleTypeDef *pHpcd);
static void     s_usbDataInStageCb(PCD_HandleTypeDef *pHpcd, uint8_t epNum);
static void     s_usbDataOutStageCb(PCD_HandleTypeDef *pHpcd, uint8_t epNum);

/* ==== Static Constants ==================================================== */

static const embrHalUsbPcdOps_t stm32UsbPcdOps = {
    .isHwPresent  = s_usbIsHwPresent,
    .start        = s_usbStart,
    .setAddress   = s_usbSetAddress,
    .epOpen       = s_usbEpOpen,
    .epClose      = s_usbEpClose,
    .epFlush      = s_usbEpFlush,
    .epSetStall   = s_usbEpSetStall,
    .epClrStall   = s_usbEpClrStall,
    .epTransmit   = s_usbEpTransmit,
    .epReceive    = s_usbEpReceive,
    .epGetRxCount = s_usbEpGetRxCount,
    .getDeviceUid = s_usbGetDeviceUid,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalUsbPcdCreate
(
    embrHalUsbPcdObj_t          *pObj,
    const embrHalUsbPcdConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || !s_isSupportedUsbId(pCfg->usb))
    {
        return false;
    }

    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->cfg = *pCfg;

    pObj->iface.pOps = &stm32UsbPcdOps;
    pObj->iface.pCtx = pHw;
    return true;
}

void
embrHalUsbPcdIrqHandler
(
    embrHalUsbPcdObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pObj->iface.pCtx;
    if (pHw->bStarted)
    {
        HAL_PCD_IRQHandler(&pHw->hpcd);
    }
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isSupportedUsbId
(
    embrHalUsbId_t id
)
{
    return (id == EMBR_HAL_USB_FS_PMA) || (id == EMBR_HAL_USB_OTG_FS);
}

static void
s_usbResetCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onReset != NULL)
    {
        pHw->cfg.pCallbacks->onReset(pHw->cfg.pCbCtx);
    }
}

static void
s_usbDisconnectCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDisconnect != NULL)
    {
        pHw->cfg.pCallbacks->onDisconnect(pHw->cfg.pCbCtx);
    }
}

static void
s_usbSuspendCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onSuspend != NULL)
    {
        pHw->cfg.pCallbacks->onSuspend(pHw->cfg.pCbCtx);
    }
}

static void
s_usbResumeCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onResume != NULL)
    {
        pHw->cfg.pCallbacks->onResume(pHw->cfg.pCbCtx);
    }
}

static void
s_usbSetupStageCb
(
    PCD_HandleTypeDef *pHpcd
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onSetup != NULL)
    {
        pHw->cfg.pCallbacks->onSetup(
            pHw->cfg.pCbCtx, (const uint8_t *)pHpcd->Setup
        );
    }
}

static void
s_usbDataInStageCb
(
    PCD_HandleTypeDef *pHpcd,
    uint8_t            epNum
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDataIn != NULL)
    {
        pHw->cfg.pCallbacks->onDataIn(pHw->cfg.pCbCtx, epNum);
    }
}

static void
s_usbDataOutStageCb
(
    PCD_HandleTypeDef *pHpcd,
    uint8_t            epNum
)
{
    stm32UsbPcd_t *pHw = (pHpcd != NULL) ? (stm32UsbPcd_t *)pHpcd->pData : NULL;
    if (pHw != NULL && pHw->cfg.pCallbacks != NULL &&
        pHw->cfg.pCallbacks->onDataOut != NULL)
    {
        pHw->cfg.pCallbacks->onDataOut(pHw->cfg.pCbCtx, epNum);
    }
}

static uint8_t
s_toStm32EpType
(
    embrHalUsbEpType_t epType
)
{
    switch (epType)
    {
        case EMBR_HAL_USB_EP_TYPE_CTRL: return EP_TYPE_CTRL;
        case EMBR_HAL_USB_EP_TYPE_ISOC: return EP_TYPE_ISOC;
        case EMBR_HAL_USB_EP_TYPE_BULK: return EP_TYPE_BULK;
        case EMBR_HAL_USB_EP_TYPE_INTR: return EP_TYPE_INTR;
        default: return EP_TYPE_BULK;
    }
}

static bool
s_usbIsHwPresent
(
    void *pCtx
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL || !s_isSupportedUsbId(pHw->cfg.usb))
    {
        return false;
    }

    __HAL_RCC_USB_CLK_ENABLE();
    /* Probe USB->CNTR (default 0x0003 after reset; unmapped reads 0). */
    const uint16_t saved = USB->CNTR;
    USB->CNTR            = USB_CNTR_FRES;
    const bool bPresent  = (USB->CNTR & USB_CNTR_FRES) != 0U;
    USB->CNTR            = saved;
    if (!bPresent)
    {
        __HAL_RCC_USB_CLK_DISABLE();
    }
    return bPresent;
}

static bool
s_usbStart
(
    void *pCtx
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL || !s_isSupportedUsbId(pHw->cfg.usb))
    {
        return false;
    }

    __HAL_RCC_USB_CLK_ENABLE();

    HAL_NVIC_SetPriority(USB_LP_IRQn, pHw->cfg.irqPrio, 0U);
    HAL_NVIC_EnableIRQ(USB_LP_IRQn);

    memset(&pHw->hpcd, 0, sizeof(pHw->hpcd));
    pHw->hpcd.Instance                     = USB;
    pHw->hpcd.pData                        = pHw;
    pHw->hpcd.Init.dev_endpoints           = 8U;
    pHw->hpcd.Init.speed                   = PCD_SPEED_FULL;
    pHw->hpcd.Init.ep0_mps                 = 64U;
    pHw->hpcd.Init.phy_itface              = PCD_PHY_EMBEDDED;
    pHw->hpcd.Init.Sof_enable              = DISABLE;
    pHw->hpcd.Init.low_power_enable        = DISABLE;
    pHw->hpcd.Init.lpm_enable              = DISABLE;
    pHw->hpcd.Init.battery_charging_enable = DISABLE;

    if (HAL_PCD_Init(&pHw->hpcd) != HAL_OK)
    {
        return false;
    }

    if (HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_RESET_CB_ID, s_usbResetCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_DISCONNECT_CB_ID, s_usbDisconnectCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_SUSPEND_CB_ID, s_usbSuspendCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_RESUME_CB_ID, s_usbResumeCb
        ) != HAL_OK ||
        HAL_PCD_RegisterCallback(
            &pHw->hpcd, HAL_PCD_SETUPSTAGE_CB_ID, s_usbSetupStageCb
        ) != HAL_OK ||
        HAL_PCD_RegisterDataInStageCallback(&pHw->hpcd, s_usbDataInStageCb) !=
            HAL_OK ||
        HAL_PCD_RegisterDataOutStageCallback(&pHw->hpcd, s_usbDataOutStageCb) !=
            HAL_OK)
    {
        return false;
    }

    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x00U, PCD_SNG_BUF, STM32_USB_PMA_EP0_OUT
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x80U, PCD_SNG_BUF, STM32_USB_PMA_EP0_IN
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x01U, PCD_SNG_BUF, STM32_USB_PMA_EP1_OUT
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x81U, PCD_SNG_BUF, STM32_USB_PMA_EP1_IN
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x82U, PCD_SNG_BUF, STM32_USB_PMA_EP2_IN
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x03U, PCD_SNG_BUF, STM32_USB_PMA_EP3_OUT
    );
    (void)HAL_PCDEx_PMAConfig(
        &pHw->hpcd, 0x83U, PCD_SNG_BUF, STM32_USB_PMA_EP3_IN
    );

    if (HAL_PCD_Start(&pHw->hpcd) != HAL_OK)
    {
        return false;
    }

    pHw->bStarted        = true;
    const uint32_t state = embrHalChipLock();
    embrHalSleepSetHold(&pHw->bHoldsClocks, true);
    embrHalChipUnlock(state);
    return true;
}

static void
s_usbSetAddress
(
    void   *pCtx,
    uint8_t address
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_SetAddress(&pHw->hpcd, address);
    }
}

static void
s_usbEpOpen
(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    embrHalUsbEpType_t epType
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Open(
            &pHw->hpcd, epAddr, maxPkt, s_toStm32EpType(epType)
        );
    }
}

static void
s_usbEpClose
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Close(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpFlush
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_Flush(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpSetStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_SetStall(&pHw->hpcd, epAddr);
    }
}

static void
s_usbEpClrStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        (void)HAL_PCD_EP_ClrStall(&pHw->hpcd, epAddr);
    }
}

static bool
s_usbEpTransmit
(
    void          *pCtx,
    uint8_t        epAddr,
    const uint8_t *pBuf,
    uint32_t       len
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Transmit(
               &pHw->hpcd, epAddr, (uint8_t *)(uintptr_t)pBuf, len
           ) == HAL_OK;
}

static bool
s_usbEpReceive
(
    void    *pCtx,
    uint8_t  epAddr,
    uint8_t *pBuf,
    uint32_t len
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    return HAL_PCD_EP_Receive(&pHw->hpcd, epAddr, pBuf, len) == HAL_OK;
}

static uint32_t
s_usbEpGetRxCount
(
    void   *pCtx,
    uint8_t epAddr
)
{
    stm32UsbPcd_t *pHw = (stm32UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return 0U;
    }
    return HAL_PCD_EP_GetRxCount(&pHw->hpcd, epAddr);
}

static void
s_usbGetDeviceUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    (void)pCtx;
    if (uidOut != NULL)
    {
        /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
        const volatile uint32_t *pUid = (const volatile uint32_t *)UID_BASE;
        uidOut[0]                     = pUid[0];
        uidOut[1]                     = pUid[1];
        uidOut[2]                     = pUid[2];
    }
}
