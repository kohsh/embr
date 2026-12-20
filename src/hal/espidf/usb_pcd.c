/**
 * @file usb_pcd.c
 * @brief ESP-IDF USB OTG device PCD HAL implementation on the shared
 *        `embr::lite_dwc2` register driver (opaque handle).
 *
 * - ESP32-P4: the high-speed DWC2 core at `0x50000000` behind the UTMI PHY
 *   (`EMBR_HAL_USB_OTG_HS_FS`).
 * - ESP32-S3: the full-speed DWC2 core at `0x60080000` behind the internal
 *   PHY (`EMBR_HAL_USB_OTG_FS`).
 *
 * ESP-IDF's USB PHY driver powers and routes the PHY; the core interrupt is
 * allocated here and dispatched to embrLiteDwc2PcdIrqHandler(). The device
 * UID is the factory MAC address (eFuse). One USB device instance.
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/usb_pcd.h>
#include <embr/lite/dwc2/dwc2.h>

/* ==== System Includes ===================================================== */
#include <esp_intr_alloc.h>
#include <esp_mac.h>
#include <esp_private/usb_phy.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <soc/interrupts.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

#if CONFIG_IDF_TARGET_ESP32P4
#define ESPIDF_USB_BASE        (0x50000000UL)
#define ESPIDF_USB_IRQ_SOURCE  (ETS_USB_OTG_INTR_SOURCE)
#define ESPIDF_USB_PHY_TARGET  (USB_PHY_TARGET_UTMI)
#define ESPIDF_USB_HS_CORE     (true)
#define ESPIDF_USB_INT_PHY     (false)
#define ESPIDF_USB_EP_COUNT    (8U)
#define ESPIDF_USB_TRDT        (9U)
#define ESPIDF_USB_RX_FIFO     (256U)
#define ESPIDF_USB_TX_FIFO_EP0 (64U)
#define ESPIDF_USB_TX_FIFO_EPN (128U)
#elif CONFIG_IDF_TARGET_ESP32S3
#define ESPIDF_USB_BASE        (0x60080000UL)
#define ESPIDF_USB_IRQ_SOURCE  (ETS_USB_INTR_SOURCE)
#define ESPIDF_USB_PHY_TARGET  (USB_PHY_TARGET_INT)
#define ESPIDF_USB_HS_CORE     (false)
#define ESPIDF_USB_INT_PHY     (true)
#define ESPIDF_USB_EP_COUNT    (6U)
#define ESPIDF_USB_TRDT        (0U)
#define ESPIDF_USB_RX_FIFO     (88U)
#define ESPIDF_USB_TX_FIFO_EP0 (16U)
#define ESPIDF_USB_TX_FIFO_EPN (48U)
#else
#error "embr::hal_espidf USB PCD supports the ESP32-P4 and ESP32-S3"
#endif

/* ==== Internal Types ====================================================== */

typedef struct espIdfUsbPlatform
{
    embrHalUsbPcdObj_t *pOwner;
    intr_handle_t       intr;
    usb_phy_handle_t    phy;
} espIdfUsbPlatform_t;

/* ==== Private Variables =================================================== */

static espIdfUsbPlatform_t s_usb = {0};

/* ==== Forward Declarations ================================================ */

static bool     s_isSupportedUsbId(embrHalUsbId_t id);
static void     s_usbIsr(void *pArg);
static uint32_t s_nowMs(void *pCtx);
static void     s_delayMs(void *pCtx, uint32_t ms);
static void     s_irqEnable(void *pCtx, bool bEnable);
static void     s_getUid(void *pCtx, uint32_t uidOut[3]);
static int      s_intrFlags(uint32_t irqPrio);

/* ==== Public Function Implementations ===================================== */

bool
embrHalUsbPcdCreate
(
    embrHalUsbPcdObj_t          *pObj,
    const embrHalUsbPcdConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL || !s_isSupportedUsbId(pCfg->usb) ||
        s_usb.pOwner != NULL)
    {
        return false;
    }

    const usb_phy_config_t phyCfg = {
        .controller = USB_PHY_CTRL_OTG,
        .target     = ESPIDF_USB_PHY_TARGET,
        .otg_mode   = USB_OTG_MODE_DEVICE,
        .otg_speed  = USB_PHY_SPEED_UNDEFINED,
    };
    if (usb_new_phy(&phyCfg, &s_usb.phy) != ESP_OK)
    {
        return false;
    }

    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = (uintptr_t)ESPIDF_USB_BASE,
        .rxFifoWords    = ESPIDF_USB_RX_FIFO,
        .txFifoWords    = {ESPIDF_USB_TX_FIFO_EP0, ESPIDF_USB_TX_FIFO_EPN,
                           ESPIDF_USB_TX_FIFO_EP0, ESPIDF_USB_TX_FIFO_EP0},
        .bInternalPhy   = ESPIDF_USB_INT_PHY,
        .bHighSpeedCore = ESPIDF_USB_HS_CORE,
        .epCount        = ESPIDF_USB_EP_COUNT,
        .gccfgValue     = 0U,
        .trdt           = ESPIDF_USB_TRDT,
    };
    const embrLiteDwc2Platform_t platform = {
        .pCtx      = &s_usb,
        .nowMs     = s_nowMs,
        .delayMs   = s_delayMs,
        .irqEnable = s_irqEnable,
        .getUid    = s_getUid,
        .regRead   = NULL,
        .regWrite  = NULL,
    };
    if (!embrLiteDwc2PcdInit(pObj, pCfg, &dwcCfg, &platform))
    {
        (void)usb_del_phy(s_usb.phy);
        s_usb.phy = NULL;
        return false;
    }

    /* Allocated masked: the driver's start() enables it. */
    if (esp_intr_alloc(
            ESPIDF_USB_IRQ_SOURCE,
            s_intrFlags(pCfg->irqPrio) | ESP_INTR_FLAG_INTRDISABLED, s_usbIsr,
            pObj, &s_usb.intr
        ) != ESP_OK)
    {
        (void)usb_del_phy(s_usb.phy);
        s_usb.phy = NULL;
        return false;
    }

    s_usb.pOwner = pObj;
    return true;
}

void
embrHalUsbPcdIrqHandler
(
    embrHalUsbPcdObj_t *pObj
)
{
    embrLiteDwc2PcdIrqHandler(pObj);
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isSupportedUsbId
(
    embrHalUsbId_t id
)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return (id == EMBR_HAL_USB_OTG_HS_FS) || (id == EMBR_HAL_USB_OTG_FS);
#else
    return id == EMBR_HAL_USB_OTG_FS;
#endif
}

static void
s_usbIsr
(
    void *pArg
)
{
    embrHalUsbPcdIrqHandler((embrHalUsbPcdObj_t *)pArg);
}

static uint32_t
s_nowMs
(
    void *pCtx
)
{
    (void)pCtx;
    return (uint32_t)((uint64_t)esp_timer_get_time() / 1000ULL);
}

static void
s_delayMs
(
    void    *pCtx,
    uint32_t ms
)
{
    (void)pCtx;
    for (uint32_t i = 0U; i < ms; ++i)
    {
        esp_rom_delay_us(1000U);
    }
}

static void
s_irqEnable
(
    void *pCtx,
    bool  bEnable
)
{
    const espIdfUsbPlatform_t *pUsb = (const espIdfUsbPlatform_t *)pCtx;
    if (pUsb == NULL || pUsb->intr == NULL)
    {
        return;
    }
    if (bEnable)
    {
        (void)esp_intr_enable(pUsb->intr);
    }
    else
    {
        (void)esp_intr_disable(pUsb->intr);
    }
}

static void
s_getUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    (void)pCtx;
    uint8_t mac[6] = {0};
    (void)esp_efuse_mac_get_default(mac);
    uidOut[0] = ((uint32_t)mac[0] << 24U) | ((uint32_t)mac[1] << 16U) |
                ((uint32_t)mac[2] << 8U) | (uint32_t)mac[3];
    uidOut[1] = ((uint32_t)mac[4] << 8U) | (uint32_t)mac[5];
    uidOut[2] = 0U;
}

static int
s_intrFlags
(
    uint32_t irqPrio
)
{
    if (irqPrio <= 5U)
    {
        return ESP_INTR_FLAG_LEVEL3;
    }
    if (irqPrio <= 10U)
    {
        return ESP_INTR_FLAG_LEVEL2;
    }
    return ESP_INTR_FLAG_LEVEL1;
}
