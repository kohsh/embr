/**
 * @file usb_cdc.c
 * @ingroup embr_boot_port_espidf
 * @brief USB CDC-ACM for update mode and test apps on the ESP DWC2 OTG
 *        controller, through `embr::lite_dwc2` (apps only):
 *        - ESP32-P4: the high-speed core at `0x50000000` behind the UTMI PHY,
 *          run at full speed.
 *        - ESP32-S3: the full-speed core at `0x60080000` behind the internal
 *          PHY.
 */

/* ==== Library Includes ==================================================== */
#include <embr/boot/port/espidf/platform.h>
#include <embr/lite/dwc2/dwc2.h>

/* ==== System Includes ===================================================== */
#include <esp_intr_alloc.h>
#include <esp_private/usb_phy.h>
#include <freertos/FreeRTOS.h>
#include <sdkconfig.h>
#include <soc/interrupts.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Private Macros ====================================================== */

#if CONFIG_IDF_TARGET_ESP32P4
#define ESP_USB_BASE       (0x50000000UL)
#define ESP_USB_IRQ_SOURCE (ETS_USB_OTG_INTR_SOURCE)
#define ESP_USB_PHY_TARGET (USB_PHY_TARGET_UTMI)
#define ESP_USB_HS_CORE    (true)
#define ESP_USB_INT_PHY    (false)
#define ESP_USB_EP_COUNT   (8U)
#define ESP_USB_TRDT       (9U)
#elif CONFIG_IDF_TARGET_ESP32S3
#define ESP_USB_BASE       (0x60080000UL)
#define ESP_USB_IRQ_SOURCE (ETS_USB_INTR_SOURCE)
#define ESP_USB_PHY_TARGET (USB_PHY_TARGET_INT)
#define ESP_USB_HS_CORE    (false)
#define ESP_USB_INT_PHY    (true)
#define ESP_USB_EP_COUNT   (6U)
#define ESP_USB_TRDT       (5U)
#else
#error "embr::boot_port_espidf USB supports the ESP32-P4 and ESP32-S3"
#endif

/* ==== Private Variables =================================================== */

static embrLiteDwc2Cdc_t s_cdc;
static usb_phy_handle_t  s_phy  = NULL;
static intr_handle_t     s_intr = NULL;
static portMUX_TYPE      s_lock = portMUX_INITIALIZER_UNLOCKED;

/* ==== Private Function Implementations ==================================== */

static void
s_usbIsr
(
    void *pArg
)
{
    (void)pArg;
    portENTER_CRITICAL_ISR(&s_lock);
    embrLiteDwc2CdcIrqHandler(&s_cdc);
    portEXIT_CRITICAL_ISR(&s_lock);
}

static uint32_t
s_usbNowMs
(
    void *pCtx
)
{
    (void)pCtx;
    return embrLiteClockNowMs();
}

static void
s_usbDelayMs
(
    void    *pCtx,
    uint32_t ms
)
{
    (void)pCtx;
    embrLiteClockDelayMs(ms);
}

static void
s_usbIrqEnable
(
    void *pCtx,
    bool  bEnable
)
{
    (void)pCtx;
    if (s_intr == NULL)
    {
        return;
    }
    if (bEnable)
    {
        (void)esp_intr_enable(s_intr);
    }
    else
    {
        (void)esp_intr_disable(s_intr);
    }
}

static void
s_usbGetUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    (void)pCtx;
    uint8_t uid[12];
    embrLiteChipUid(uid);
    (void)memcpy(uidOut, uid, sizeof uid);
}

static int
s_intrFlags
(
    uint8_t level
)
{
    switch (level)
    {
        case 3U: return ESP_INTR_FLAG_LEVEL3;
        case 2U: return ESP_INTR_FLAG_LEVEL2;
        default: return ESP_INTR_FLAG_LEVEL1;
    }
}

/* ==== Public Function Implementations ===================================== */

bool
embrLiteUsbStart
(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
)
{
    if ((pUsb == NULL) || (pIdentity == NULL))
    {
        return false;
    }
    if (s_phy == NULL)
    {
        const usb_phy_config_t phyCfg = {
            .controller = USB_PHY_CTRL_OTG,
            .target     = ESP_USB_PHY_TARGET,
            .otg_mode   = USB_OTG_MODE_DEVICE,
            .otg_speed  = USB_PHY_SPEED_UNDEFINED,
        };
        if (usb_new_phy(&phyCfg, &s_phy) != ESP_OK)
        {
            s_phy = NULL;
            return false;
        }
    }
    if ((s_intr == NULL) &&
        (esp_intr_alloc(
             ESP_USB_IRQ_SOURCE,
             s_intrFlags(pUsb->irqLevel) | ESP_INTR_FLAG_INTRDISABLED, s_usbIsr,
             NULL, &s_intr
         ) != ESP_OK))
    {
        s_intr = NULL;
        return false;
    }
    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = (uintptr_t)ESP_USB_BASE,
        .rxFifoWords    = 128U,
        .txFifoWords    = {16U, 64U, 16U, 0U},
        .bInternalPhy   = ESP_USB_INT_PHY,
        .bHighSpeedCore = ESP_USB_HS_CORE,
        .epCount        = ESP_USB_EP_COUNT,
        .gccfgValue     = 0U,
        .trdt           = ESP_USB_TRDT,
    };
    const embrLiteDwc2Identity_t dwcId = {
        .vid           = pIdentity->vid,
        .pid           = pIdentity->pid,
        .bcdDevice     = pIdentity->bcdDevice,
        .pManufacturer = pIdentity->pManufacturer,
        .pProduct      = pIdentity->pProduct,
        .pSerialPrefix = pIdentity->pSerialPrefix,
    };
    const embrLiteDwc2Platform_t dwcPlat = {
        .pCtx      = NULL,
        .nowMs     = s_usbNowMs,
        .delayMs   = s_usbDelayMs,
        .irqEnable = s_usbIrqEnable,
        .getUid    = s_usbGetUid,
        .regRead   = NULL,
        .regWrite  = NULL,
    };
    return embrLiteDwc2CdcStart(&s_cdc, &dwcCfg, &dwcId, &dwcPlat);
}

size_t
embrLiteUsbRead
(
    uint8_t *pDst,
    size_t   maxLen
)
{
    return embrLiteDwc2CdcRead(&s_cdc, pDst, maxLen);
}

bool
embrLiteUsbWrite
(
    const uint8_t *pData,
    size_t         len
)
{
    return embrLiteDwc2CdcWrite(&s_cdc, pData, len);
}

bool
embrLiteUsbTakeTouch
(
    void
)
{
    /* Read and clear in one step: the interrupt that sets the flag must not
     * land between the two. */
    portENTER_CRITICAL(&s_lock);
    const bool bTouch = embrLiteDwc2CdcTakeTouch(&s_cdc);
    portEXIT_CRITICAL(&s_lock);
    return bTouch;
}

void
embrLiteUsbStop
(
    void
)
{
    embrLiteDwc2CdcStop(&s_cdc);
    s_usbIrqEnable(NULL, false);
}
