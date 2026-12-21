/**
 * @file usb_cdc.c
 * @ingroup embr_lite_stm32f4
 * @brief STM32F4 CDC-ACM serial port wrapper delegating to `embr::lite_dwc2`.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/dwc2/dwc2.h>
#include <embr/lite/stm32f4/clock.h>
#include <embr/lite/stm32f4/pin.h>
#include <embr/lite/stm32f4/usb_cdc.h>

/* ==== System Includes ===================================================== */
#include <stm32f4xx.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Variables =================================================== */

static embrLiteDwc2Cdc_t s_cdc;

/* ==== Private Function Implementations ==================================== */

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
    if (bEnable)
    {
        NVIC_EnableIRQ(OTG_FS_IRQn);
    }
    else
    {
        NVIC_DisableIRQ(OTG_FS_IRQn);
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
    const volatile uint32_t *pUid = (const volatile uint32_t *)UID_BASE;
    uidOut[0]                     = pUid[0];
    uidOut[1]                     = pUid[1];
    uidOut[2]                     = pUid[2];
}

/* ==== Interrupt Handlers ================================================== */

void OTG_FS_IRQHandler(void);

void
OTG_FS_IRQHandler
(
    void
)
{
    embrLiteDwc2CdcIrqHandler(&s_cdc);
}

/* ==== Public Function Implementations ===================================== */

bool
embrLiteUsbStart
(
    const embrLiteUsb_t         *pUsb,
    const embrLiteUsbIdentity_t *pIdentity
)
{
    if (pUsb == NULL || pIdentity == NULL)
    {
        return false;
    }

    embrLitePinAlternate(pUsb->dm, pUsb->af);
    embrLitePinAlternate(pUsb->dp, pUsb->af);
    RCC->AHB2ENR |= RCC_AHB2ENR_OTGFSEN;
    (void)RCC->AHB2ENR;

    NVIC_SetPriority(OTG_FS_IRQn, pUsb->irqPriority);

    const embrLiteDwc2Config_t dwcCfg = {
        .baseAddr       = (uintptr_t)USB_OTG_FS_PERIPH_BASE,
        .rxFifoWords    = 128U,
        .txFifoWords    = {16U, 64U, 16U, 0U},
        .bInternalPhy   = true,
        .bHighSpeedCore = false,
        .epCount        = 4U,
        .gccfgValue     = USB_OTG_GCCFG_PWRDWN | USB_OTG_GCCFG_NOVBUSSENS,
        .trdt           = 6U,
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

uint32_t
embrLiteUsbBaud
(
    void
)
{
    return embrLiteDwc2CdcBaud(&s_cdc);
}

bool
embrLiteUsbDtr
(
    void
)
{
    return embrLiteDwc2CdcDtr(&s_cdc);
}

bool
embrLiteUsbTakeTouch
(
    void
)
{
    /* Read and clear in one step: the interrupt that sets the flag must not
     * land between the two, or the touch is lost. PRIMASK, not the NVIC, so
     * a stopped port's interrupt stays off. */
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    const bool bTouch = embrLiteDwc2CdcTakeTouch(&s_cdc);
    __set_PRIMASK(primask);
    return bTouch;
}

void
embrLiteUsbStop
(
    void
)
{
    const bool bWasStarted = s_cdc.bStarted;
    embrLiteDwc2CdcStop(&s_cdc);
    if (bWasStarted)
    {
        RCC->AHB2RSTR |= RCC_AHB2RSTR_OTGFSRST;
        RCC->AHB2RSTR &= ~RCC_AHB2RSTR_OTGFSRST;
    }
}
