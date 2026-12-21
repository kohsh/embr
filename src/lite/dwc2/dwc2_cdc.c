/**
 * @file dwc2_cdc.c
 * @ingroup embr_lite_dwc2
 * @brief Minimal polling/ISR CDC-ACM transport on the Synopsys DWC2 core.
 */

/* ==== Application Includes ================================================ */
#include "dwc2_internal.h"

/* ==== Standard Library Includes =========================================== */
#include <string.h>

/* ==== Private Macros ====================================================== */

#define CDC_EP0_SIZE         (64U)
#define CDC_BULK_SIZE        (64U)
#define CDC_NOTIFY_SIZE      (8U)
#define CDC_EP_DATA          (1U)
#define CDC_EP_NOTIFY        (2U)
#define CDC_EP0_SETUP_TSIZ   ((3UL << 29U) | (1UL << 19U) | 24U)
#define CDC_EP0_OUT_TSIZ     ((3UL << 29U) | (1UL << 19U) | CDC_EP0_SIZE)
#define CDC_TSIZ_ONE(n)      ((1UL << 19U) | (uint32_t)(n))
#define CDC_EPTYPE_BULK      (2UL)
#define CDC_EPTYPE_INTERRUPT (3UL)
#define CDC_WRITE_TIMEOUT_MS (50U)
#define CDC_TOUCH_BAUD       (1200U)

#define USB_REQ_GET_STATUS             (0x00U)
#define USB_REQ_SET_ADDRESS            (0x05U)
#define USB_REQ_GET_DESCRIPTOR         (0x06U)
#define USB_REQ_GET_CONFIGURATION      (0x08U)
#define USB_REQ_SET_CONFIGURATION      (0x09U)
#define USB_REQ_GET_INTERFACE          (0x0AU)
#define CDC_REQ_SET_LINE_CODING        (0x20U)
#define CDC_REQ_GET_LINE_CODING        (0x21U)
#define CDC_REQ_SET_CONTROL_LINE_STATE (0x22U)
#define USB_REQ_TYPE_MASK              (0x60U)
#define USB_REQ_TYPE_CLASS             (0x20U)
#define USB_DESC_DEVICE                (1U)
#define USB_DESC_CONFIG                (2U)
#define USB_DESC_STRING                (3U)

/* ==== Static Constants ==================================================== */

static const uint8_t kConfigDesc[67] = {
    9U,
    2U,
    67U,
    0U,
    2U,
    1U,
    0U,
    0x80U,
    250U,
    9U,
    4U,
    0U,
    0U,
    1U,
    2U,
    2U,
    1U,
    0U,
    5U,
    0x24U,
    0x00U,
    0x10U,
    0x01U,
    5U,
    0x24U,
    0x01U,
    0x00U,
    1U,
    4U,
    0x24U,
    0x02U,
    0x02U,
    5U,
    0x24U,
    0x06U,
    0U,
    1U,
    7U,
    5U,
    0x80U | CDC_EP_NOTIFY,
    3U,
    CDC_NOTIFY_SIZE,
    0U,
    16U,
    9U,
    4U,
    1U,
    0U,
    2U,
    0x0AU,
    0U,
    0U,
    0U,
    7U,
    5U,
    CDC_EP_DATA,
    2U,
    CDC_BULK_SIZE,
    0U,
    0U,
    7U,
    5U,
    0x80U | CDC_EP_DATA,
    2U,
    CDC_BULK_SIZE,
    0U,
    0U,
};

static const uint8_t kLangIdDesc[4] = {4U, USB_DESC_STRING, 0x09U, 0x04U};

static const uint8_t kDefaultLineCoding[7] = {
    0x00U, 0xC2U, 0x01U, 0x00U, 0x00U, 0x00U, 0x08U,
};

/* ==== Private Function Implementations ==================================== */

static void
s_sendPacket
(
    const embrLiteDwc2Cdc_t *pDev,
    uint32_t                 ep,
    const uint8_t           *pData,
    uint32_t                 len
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;

    s_dwc2RegWrite(base, pPlat, DWC2_DIEPTSIZ(ep), CDC_TSIZ_ONE(len));
    uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(ep));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DIEPCTL(ep),
        ctl | DWC2_DEPCTL_CNAK | DWC2_DEPCTL_EPENA
    );
    for (uint32_t i = 0U; i < len; i += 4U)
    {
        uint32_t word = 0U;
        for (uint32_t b = 0U; (b < 4U) && ((i + b) < len); ++b)
        {
            word |= (uint32_t)pData[i + b] << (8U * b);
        }
        s_dwc2RegWrite(base, pPlat, DWC2_FIFO(ep), word);
    }
}

static void
s_ep0Receive
(
    const embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;

    s_dwc2RegWrite(base, pPlat, DWC2_DOEPTSIZ(0U), CDC_EP0_OUT_TSIZ);
    uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(0U));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPCTL(0U),
        ctl | DWC2_DEPCTL_CNAK | DWC2_DEPCTL_EPENA
    );
}

static void
s_ep0SendNext
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uint16_t n =
        (pDev->ep0TxLeft > CDC_EP0_SIZE) ? CDC_EP0_SIZE : pDev->ep0TxLeft;
    if (n < CDC_EP0_SIZE)
    {
        pDev->bEp0Zlp = false;
    }
    s_sendPacket(pDev, 0U, pDev->pEp0Tx, n);
    pDev->pEp0Tx    += n;
    pDev->ep0TxLeft  = (uint16_t)(pDev->ep0TxLeft - n);
}

static void
s_ep0Send
(
    embrLiteDwc2Cdc_t *pDev,
    const uint8_t     *pData,
    uint16_t           len
)
{
    const uint16_t wLength =
        (uint16_t)((uint32_t)pDev->setup[6] | ((uint32_t)pDev->setup[7] << 8U));
    if (len > wLength)
    {
        len = wLength;
    }
    pDev->pEp0Tx    = pData;
    pDev->ep0TxLeft = len;
    pDev->bEp0Zlp   = (len < wLength) && ((len % CDC_EP0_SIZE) == 0U);
    pDev->ep0State  = EMBR_LITE_DWC2_EP0_DATA_IN;
    s_ep0SendNext(pDev);
}

static void
s_ep0Status
(
    embrLiteDwc2Cdc_t *pDev
)
{
    pDev->ep0State = EMBR_LITE_DWC2_EP0_STATUS_IN;
    s_sendPacket(pDev, 0U, NULL, 0U);
}

static void
s_ep0Stall
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;

    uint32_t ictl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(0U));
    s_dwc2RegWrite(base, pPlat, DWC2_DIEPCTL(0U), ictl | DWC2_DEPCTL_STALL);
    uint32_t octl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(0U));
    s_dwc2RegWrite(base, pPlat, DWC2_DOEPCTL(0U), octl | DWC2_DEPCTL_STALL);
    pDev->ep0State = EMBR_LITE_DWC2_EP0_IDLE;
}

static uint16_t
s_stringDesc
(
    embrLiteDwc2Cdc_t *pDev,
    const char        *pText
)
{
    uint16_t n = 0U;
    while ((pText != NULL) && (pText[n] != '\0') &&
           (n < ((CDC_EP0_SIZE / 2U) - 1U)))
    {
        pDev->ep0Buf[2U + (2U * n)]  = (uint8_t)pText[n];
        pDev->ep0Buf[3U + (2U * n)]  = 0U;
        n                           += 1U;
    }
    pDev->ep0Buf[0] = (uint8_t)(2U + (2U * n));
    pDev->ep0Buf[1] = USB_DESC_STRING;
    return pDev->ep0Buf[0];
}

static uint16_t
s_serialDesc
(
    embrLiteDwc2Cdc_t *pDev
)
{
    static const char kHex[] = "0123456789ABCDEF";
    uint32_t          uid[3] = {0U, 0U, 0U};
    if (pDev->platform.getUid != NULL)
    {
        pDev->platform.getUid(pDev->platform.pCtx, uid);
    }
    const uint32_t hi = uid[0] ^ (uid[2] << 16U) ^ (uid[2] >> 16U);
    const uint32_t lo = uid[1] ^ uid[2];
    char           text[32];
    size_t         n = (pDev->identity.pSerialPrefix != NULL)
                           ? strlen(pDev->identity.pSerialPrefix)
                           : 0U;
    if (n > 19U)
    {
        n = 19U;
    }
    if (n > 0U)
    {
        (void)memcpy(text, pDev->identity.pSerialPrefix, n);
    }
    for (uint32_t i = 0U; i < 12U; ++i)
    {
        const uint32_t word  = (i < 6U) ? hi : lo;
        const uint32_t shift = (5U - (i % 6U)) * 4U;
        text[n++]            = kHex[(word >> shift) & 0xFU];
    }
    text[n] = '\0';
    return s_stringDesc(pDev, text);
}

static void
s_getDescriptor
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uint8_t type  = pDev->setup[3];
    const uint8_t index = pDev->setup[2];
    if (type == USB_DESC_DEVICE)
    {
        s_ep0Send(pDev, pDev->deviceDesc, sizeof(pDev->deviceDesc));
    }
    else if (type == USB_DESC_CONFIG)
    {
        s_ep0Send(pDev, kConfigDesc, sizeof(kConfigDesc));
    }
    else if ((type == USB_DESC_STRING) && (index == 0U))
    {
        s_ep0Send(pDev, kLangIdDesc, sizeof(kLangIdDesc));
    }
    else if ((type == USB_DESC_STRING) && (index == 1U))
    {
        s_ep0Send(
            pDev, pDev->ep0Buf, s_stringDesc(pDev, pDev->identity.pManufacturer)
        );
    }
    else if ((type == USB_DESC_STRING) && (index == 2U))
    {
        s_ep0Send(
            pDev, pDev->ep0Buf, s_stringDesc(pDev, pDev->identity.pProduct)
        );
    }
    else if ((type == USB_DESC_STRING) && (index == 3U))
    {
        s_ep0Send(pDev, pDev->ep0Buf, s_serialDesc(pDev));
    }
    else
    {
        s_ep0Stall(pDev);
    }
}

static void
s_dataReceive
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uint16_t head = pDev->rxHead;
    const uint16_t tail = embrHalAtomicLoadU16Acq(&pDev->rxTail);
    const uint16_t used =
        (uint16_t)((uint16_t)(head - tail) & (EMBR_LITE_DWC2_CDC_RX_RING - 1U));
    if ((EMBR_LITE_DWC2_CDC_RX_RING - 1U - used) < CDC_BULK_SIZE)
    {
        embrHalAtomicStoreBoolRel(&pDev->bOutPaused, true);
        return;
    }
    embrHalAtomicStoreBoolRel(&pDev->bOutPaused, false);
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPTSIZ(CDC_EP_DATA), CDC_TSIZ_ONE(CDC_BULK_SIZE)
    );
    uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(CDC_EP_DATA));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPCTL(CDC_EP_DATA),
        ctl | DWC2_DEPCTL_CNAK | DWC2_DEPCTL_EPENA
    );
}

static void
s_configure
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;

    s_dwc2RegWrite(
        base, pPlat, DWC2_DIEPCTL(CDC_EP_DATA),
        DWC2_DEPCTL_USBAEP | DWC2_DEPCTL_SD0PID_SEVNFRM |
            (CDC_EPTYPE_BULK << DWC2_DEPCTL_EPTYP_POS) |
            ((uint32_t)CDC_EP_DATA << DWC2_DEPCTL_TXFNUM_POS) | CDC_BULK_SIZE
    );
    s_dwc2RegWrite(
        base, pPlat, DWC2_DIEPCTL(CDC_EP_NOTIFY),
        DWC2_DEPCTL_USBAEP | DWC2_DEPCTL_SD0PID_SEVNFRM |
            (CDC_EPTYPE_INTERRUPT << DWC2_DEPCTL_EPTYP_POS) |
            ((uint32_t)CDC_EP_NOTIFY << DWC2_DEPCTL_TXFNUM_POS) |
            CDC_NOTIFY_SIZE
    );
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPCTL(CDC_EP_DATA),
        DWC2_DEPCTL_USBAEP | DWC2_DEPCTL_SD0PID_SEVNFRM |
            (CDC_EPTYPE_BULK << DWC2_DEPCTL_EPTYP_POS) | CDC_BULK_SIZE
    );
    uint32_t daintmsk = s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);
    s_dwc2RegWrite(
        base, pPlat, DWC2_DAINTMSK,
        daintmsk | (1UL << CDC_EP_DATA) | (1UL << (16U + CDC_EP_DATA))
    );
    pDev->bTxBusy     = false;
    pDev->bConfigured = true;
    s_dataReceive(pDev);
}

static void
s_standardRequest
(
    embrLiteDwc2Cdc_t *pDev
)
{
    static const uint8_t          kZeros[2] = {0U, 0U};
    static const uint8_t          kOne      = 1U;
    const uintptr_t               base      = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat     = &pDev->platform;

    switch (pDev->setup[1])
    {
        case USB_REQ_GET_DESCRIPTOR: s_getDescriptor(pDev); break;
        case USB_REQ_SET_ADDRESS:
        {
            uint32_t dcfg = s_dwc2RegRead(base, pPlat, DWC2_DCFG);
            dcfg = (dcfg & ~DWC2_DCFG_DAD_MSK) |
                   (((uint32_t)pDev->setup[2] & 0x7FU) << DWC2_DCFG_DAD_POS);
            s_dwc2RegWrite(base, pPlat, DWC2_DCFG, dcfg);
            s_ep0Status(pDev);
            break;
        }
        case USB_REQ_SET_CONFIGURATION:
            if (pDev->setup[2] == 1U)
            {
                s_configure(pDev);
            }
            else
            {
                pDev->bConfigured = false;
            }
            s_ep0Status(pDev);
            break;
        case USB_REQ_GET_CONFIGURATION:
            s_ep0Send(pDev, pDev->bConfigured ? &kOne : kZeros, 1U);
            break;
        case USB_REQ_GET_STATUS: s_ep0Send(pDev, kZeros, 2U); break;
        case USB_REQ_GET_INTERFACE: s_ep0Send(pDev, kZeros, 1U); break;
        default: s_ep0Status(pDev); break;
    }
}

static void
s_classRequest
(
    embrLiteDwc2Cdc_t *pDev
)
{
    switch (pDev->setup[1])
    {
        case CDC_REQ_SET_LINE_CODING:
            pDev->ep0State = EMBR_LITE_DWC2_EP0_DATA_OUT;
            s_ep0Receive(pDev);
            break;
        case CDC_REQ_GET_LINE_CODING:
            s_ep0Send(pDev, pDev->lineCoding, sizeof(pDev->lineCoding));
            break;
        case CDC_REQ_SET_CONTROL_LINE_STATE:
        {
            const bool bDtr = (pDev->setup[2] & 1U) != 0U;
            if (pDev->bDtr && !bDtr &&
                (embrLiteDwc2CdcBaud(pDev) == CDC_TOUCH_BAUD))
            {
                pDev->bTouch = true;
            }
            pDev->bDtr = bDtr;
            s_ep0Status(pDev);
            break;
        }
        default: s_ep0Status(pDev); break;
    }
}

static void
s_onSetup
(
    embrLiteDwc2Cdc_t *pDev
)
{
    if ((pDev->setup[0] & USB_REQ_TYPE_MASK) == USB_REQ_TYPE_CLASS)
    {
        s_classRequest(pDev);
    }
    else if ((pDev->setup[0] & USB_REQ_TYPE_MASK) == 0U)
    {
        s_standardRequest(pDev);
    }
    else
    {
        s_ep0Stall(pDev);
    }
    if (pDev->ep0State == EMBR_LITE_DWC2_EP0_IDLE)
    {
        s_dwc2RegWrite(
            pDev->cfg.baseAddr, &pDev->platform, DWC2_DOEPTSIZ(0U),
            CDC_EP0_SETUP_TSIZ
        );
    }
}

static void
s_readFifo
(
    const embrLiteDwc2Cdc_t *pDev,
    uint8_t                 *pDst,
    uint32_t                 len
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;

    for (uint32_t i = 0U; i < len; i += 4U)
    {
        const uint32_t word = s_dwc2RegRead(base, pPlat, DWC2_FIFO(0U));
        for (uint32_t b = 0U; (b < 4U) && ((i + b) < len) && (pDst != NULL);
             ++b)
        {
            pDst[i + b] = (uint8_t)(word >> (8U * b));
        }
    }
}

static void
s_onRxLevel
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uint32_t status =
        s_dwc2RegRead(pDev->cfg.baseAddr, &pDev->platform, DWC2_GRXSTSP);
    const uint32_t ep    = status & 0xFU;
    const uint32_t count = (status >> 4U) & 0x7FFU;
    const uint32_t pkt   = (status >> 17U) & 0xFU;

    if (pkt == DWC2_PKT_SETUP_DATA)
    {
        s_readFifo(pDev, pDev->setup, 8U);
    }
    else if ((pkt == DWC2_PKT_OUT_DATA) && (ep == 0U))
    {
        s_readFifo(
            pDev, pDev->ep0Buf, (count < CDC_EP0_SIZE) ? count : CDC_EP0_SIZE
        );
    }
    else if ((pkt == DWC2_PKT_OUT_DATA) && (ep == CDC_EP_DATA))
    {
        uint8_t packet[CDC_BULK_SIZE];
        s_readFifo(
            pDev, packet, (count <= CDC_BULK_SIZE) ? count : CDC_BULK_SIZE
        );
        if (count > CDC_BULK_SIZE)
        {
            s_readFifo(pDev, NULL, count - CDC_BULK_SIZE);
        }
        const uint32_t take = (count <= CDC_BULK_SIZE) ? count : CDC_BULK_SIZE;
        uint16_t       head = pDev->rxHead;
        const uint16_t tail = embrHalAtomicLoadU16Acq(&pDev->rxTail);
        for (uint32_t i = 0U; i < take; ++i)
        {
            const uint16_t next =
                (uint16_t)((head + 1U) & (EMBR_LITE_DWC2_CDC_RX_RING - 1U));
            if (next != tail)
            {
                pDev->rx[head] = packet[i];
                head           = next;
            }
        }
        embrHalAtomicStoreU16Rel(&pDev->rxHead, head);
    }
    else
    {
        s_readFifo(pDev, NULL, count);
    }
}

static void
s_onOutEndpoints
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;
    const uint32_t daint = s_dwc2RegRead(base, pPlat, DWC2_DAINT) &
                           s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);

    if ((daint & (1UL << 16U)) != 0U)
    {
        const uint32_t flags = s_dwc2RegRead(base, pPlat, DWC2_DOEPINT(0U));
        s_dwc2RegWrite(base, pPlat, DWC2_DOEPINT(0U), flags);
        if ((flags & DWC2_DOEPINT_XFRC) != 0U)
        {
            if (pDev->ep0State == EMBR_LITE_DWC2_EP0_DATA_OUT)
            {
                (void)memcpy(
                    pDev->lineCoding, pDev->ep0Buf, sizeof(pDev->lineCoding)
                );
                embrHalAtomicFenceRel();
                s_ep0Status(pDev);
            }
            else if (pDev->ep0State == EMBR_LITE_DWC2_EP0_STATUS_OUT)
            {
                pDev->ep0State = EMBR_LITE_DWC2_EP0_IDLE;
                s_dwc2RegWrite(
                    base, pPlat, DWC2_DOEPTSIZ(0U), CDC_EP0_SETUP_TSIZ
                );
            }
        }
        if ((flags & DWC2_DOEPINT_STUP) != 0U)
        {
            pDev->ep0State = EMBR_LITE_DWC2_EP0_IDLE;
            s_onSetup(pDev);
        }
    }
    if ((daint & (1UL << (16U + CDC_EP_DATA))) != 0U)
    {
        const uint32_t flags =
            s_dwc2RegRead(base, pPlat, DWC2_DOEPINT(CDC_EP_DATA));
        s_dwc2RegWrite(base, pPlat, DWC2_DOEPINT(CDC_EP_DATA), flags);
        if ((flags & DWC2_DOEPINT_XFRC) != 0U)
        {
            s_dataReceive(pDev);
        }
    }
}

static void
s_onInEndpoints
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;
    const uint32_t daint = s_dwc2RegRead(base, pPlat, DWC2_DAINT) &
                           s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);

    if (((daint & 1U) != 0U) && ((s_dwc2RegRead(base, pPlat, DWC2_DIEPINT(0U)) &
                                  DWC2_DIEPINT_XFRC) != 0U))
    {
        s_dwc2RegWrite(base, pPlat, DWC2_DIEPINT(0U), DWC2_DIEPINT_XFRC);
        if (pDev->ep0State == EMBR_LITE_DWC2_EP0_DATA_IN)
        {
            if ((pDev->ep0TxLeft > 0U) || pDev->bEp0Zlp)
            {
                s_ep0SendNext(pDev);
            }
            else
            {
                pDev->ep0State = EMBR_LITE_DWC2_EP0_STATUS_OUT;
                s_ep0Receive(pDev);
            }
        }
        else if (pDev->ep0State == EMBR_LITE_DWC2_EP0_STATUS_IN)
        {
            pDev->ep0State = EMBR_LITE_DWC2_EP0_IDLE;
            s_dwc2RegWrite(base, pPlat, DWC2_DOEPTSIZ(0U), CDC_EP0_SETUP_TSIZ);
        }
    }
    if (((daint & (1UL << CDC_EP_DATA)) != 0U) &&
        ((s_dwc2RegRead(base, pPlat, DWC2_DIEPINT(CDC_EP_DATA)) &
          DWC2_DIEPINT_XFRC) != 0U))
    {
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPINT(CDC_EP_DATA), DWC2_DIEPINT_XFRC
        );
        embrHalAtomicStoreBoolRel(&pDev->bTxBusy, false);
    }
}

static void
s_onReset
(
    embrLiteDwc2Cdc_t *pDev
)
{
    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;
    const uint8_t                 epCount =
        (pDev->cfg.epCount > 0U && pDev->cfg.epCount <= EMBR_LITE_DWC2_MAX_EPS)
            ? pDev->cfg.epCount
            : 4U;

    uint32_t dctl = s_dwc2RegRead(base, pPlat, DWC2_DCTL);
    s_dwc2RegWrite(base, pPlat, DWC2_DCTL, dctl & ~DWC2_DCTL_RWUSIG);
    s_dwc2FlushTx(base, pPlat, DWC2_ALL_TX_FIFOS);

    for (uint8_t ep = 0U; ep < epCount; ++ep)
    {
        s_dwc2RegWrite(base, pPlat, DWC2_DIEPINT(ep), DWC2_EPINT_ALL);
        uint32_t ictl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(ep));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPCTL(ep), ictl & ~DWC2_DEPCTL_STALL
        );
        s_dwc2RegWrite(base, pPlat, DWC2_DOEPINT(ep), DWC2_EPINT_ALL);
        uint32_t octl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(ep));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DOEPCTL(ep), octl & ~DWC2_DEPCTL_STALL
        );
    }

    s_dwc2RegWrite(base, pPlat, DWC2_DAINTMSK, (1UL << 0U) | (1UL << 16U));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPMSK, DWC2_DOEPMSK_STUPM | DWC2_DOEPMSK_XFRCM
    );
    s_dwc2RegWrite(base, pPlat, DWC2_DIEPMSK, DWC2_DIEPMSK_XFRCM);
    uint32_t dcfg = s_dwc2RegRead(base, pPlat, DWC2_DCFG);
    s_dwc2RegWrite(base, pPlat, DWC2_DCFG, dcfg & ~DWC2_DCFG_DAD_MSK);
    s_dwc2RegWrite(base, pPlat, DWC2_DOEPTSIZ(0U), CDC_EP0_SETUP_TSIZ);

    pDev->ep0State    = EMBR_LITE_DWC2_EP0_IDLE;
    pDev->bConfigured = false;
    pDev->bDtr        = false;
    pDev->bSuspended  = false;
    pDev->bTxBusy     = false;
}

/* ==== Public Function Implementations ===================================== */

bool
embrLiteDwc2CdcStart
(
    embrLiteDwc2Cdc_t            *pDev,
    const embrLiteDwc2Config_t   *pCfg,
    const embrLiteDwc2Identity_t *pIdentity,
    const embrLiteDwc2Platform_t *pPlatform
)
{
    static const uint8_t kDeviceDesc[18] = {
        18U,   USB_DESC_DEVICE,
        0x00U, 0x02U,
        0x02U, 0x02U,
        0x00U, CDC_EP0_SIZE,
        0U,    0U,
        0U,    0U,
        0U,    0U,
        1U,    2U,
        3U,    1U,
    };
    if (pDev == NULL || pCfg == NULL || pIdentity == NULL ||
        pCfg->baseAddr == 0U)
    {
        return false;
    }

    (void)memset(pDev, 0, sizeof(*pDev));
    pDev->cfg      = *pCfg;
    pDev->identity = *pIdentity;
    if (pPlatform != NULL)
    {
        pDev->platform = *pPlatform;
    }
    (void)memcpy(pDev->deviceDesc, kDeviceDesc, sizeof(kDeviceDesc));
    pDev->deviceDesc[8]  = (uint8_t)pIdentity->vid;
    pDev->deviceDesc[9]  = (uint8_t)(pIdentity->vid >> 8U);
    pDev->deviceDesc[10] = (uint8_t)pIdentity->pid;
    pDev->deviceDesc[11] = (uint8_t)(pIdentity->pid >> 8U);
    pDev->deviceDesc[12] = (uint8_t)pIdentity->bcdDevice;
    pDev->deviceDesc[13] = (uint8_t)(pIdentity->bcdDevice >> 8U);
    (void)memcpy(
        pDev->lineCoding, kDefaultLineCoding, sizeof(kDefaultLineCoding)
    );

    if (!s_dwc2CoreInit(&pDev->cfg, &pDev->platform))
    {
        return false;
    }

    pDev->bStarted = true;
    if (pDev->platform.irqEnable != NULL)
    {
        pDev->platform.irqEnable(pDev->platform.pCtx, true);
    }
    uint32_t gahb =
        s_dwc2RegRead(pDev->cfg.baseAddr, &pDev->platform, DWC2_GAHBCFG);
    s_dwc2RegWrite(
        pDev->cfg.baseAddr, &pDev->platform, DWC2_GAHBCFG,
        gahb | DWC2_GAHBCFG_GINT
    );
    uint32_t dctl =
        s_dwc2RegRead(pDev->cfg.baseAddr, &pDev->platform, DWC2_DCTL);
    s_dwc2RegWrite(
        pDev->cfg.baseAddr, &pDev->platform, DWC2_DCTL, dctl & ~DWC2_DCTL_SDIS
    );
    return true;
}

void
embrLiteDwc2CdcIrqHandler
(
    embrLiteDwc2Cdc_t *pDev
)
{
    if (pDev == NULL || !pDev->bStarted)
    {
        return;
    }

    const uintptr_t               base  = pDev->cfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pDev->platform;
    const uint32_t pending = s_dwc2RegRead(base, pPlat, DWC2_GINTSTS) &
                             s_dwc2RegRead(base, pPlat, DWC2_GINTMSK);

    if ((pending & DWC2_GINTSTS_USBRST) != 0U)
    {
        s_onReset(pDev);
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_USBRST);
    }
    if ((pending & DWC2_GINTSTS_ENUMDNE) != 0U)
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(0U));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPCTL(0U), ctl & ~DWC2_DEPCTL_MPSIZ_MSK
        );
        uint32_t dctl = s_dwc2RegRead(base, pPlat, DWC2_DCTL);
        s_dwc2RegWrite(base, pPlat, DWC2_DCTL, dctl | DWC2_DCTL_CGINAK);
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_ENUMDNE);
    }
    if ((pending & DWC2_GINTSTS_RXFLVL) != 0U)
    {
        uint32_t msk = s_dwc2RegRead(base, pPlat, DWC2_GINTMSK);
        s_dwc2RegWrite(base, pPlat, DWC2_GINTMSK, msk & ~DWC2_GINTSTS_RXFLVL);
        s_onRxLevel(pDev);
        s_dwc2RegWrite(base, pPlat, DWC2_GINTMSK, msk);
    }
    if ((pending & DWC2_GINTSTS_OEPINT) != 0U)
    {
        s_onOutEndpoints(pDev);
    }
    if ((pending & DWC2_GINTSTS_IEPINT) != 0U)
    {
        s_onInEndpoints(pDev);
    }
    if ((pending & DWC2_GINTSTS_USBSUSP) != 0U)
    {
        pDev->bSuspended = true;
        s_dwc2FlushTx(base, pPlat, CDC_EP_DATA);
        pDev->bTxBusy = false;
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_USBSUSP);
    }
    if ((pending & DWC2_GINTSTS_WKUINT) != 0U)
    {
        pDev->bSuspended = false;
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_WKUINT);
    }
}

size_t
embrLiteDwc2CdcRead
(
    embrLiteDwc2Cdc_t *pDev,
    uint8_t           *pDst,
    size_t             maxLen
)
{
    if (pDev == NULL || pDst == NULL || maxLen == 0U)
    {
        return 0U;
    }

    size_t         n    = 0U;
    uint16_t       tail = pDev->rxTail;
    const uint16_t head = embrHalAtomicLoadU16Acq(&pDev->rxHead);
    while ((n < maxLen) && (tail != head))
    {
        pDst[n++] = pDev->rx[tail];
        tail      = (uint16_t)((tail + 1U) & (EMBR_LITE_DWC2_CDC_RX_RING - 1U));
    }
    embrHalAtomicStoreU16Rel(&pDev->rxTail, tail);
    if (embrHalAtomicLoadBoolAcq(&pDev->bOutPaused))
    {
        if (pDev->platform.irqEnable != NULL)
        {
            pDev->platform.irqEnable(pDev->platform.pCtx, false);
        }
        if (embrHalAtomicLoadBoolAcq(&pDev->bOutPaused) &&
            embrHalAtomicLoadBoolAcq(&pDev->bConfigured))
        {
            s_dataReceive(pDev);
        }
        if (pDev->platform.irqEnable != NULL)
        {
            pDev->platform.irqEnable(pDev->platform.pCtx, true);
        }
    }
    return n;
}

bool
embrLiteDwc2CdcWrite
(
    embrLiteDwc2Cdc_t *pDev,
    const uint8_t     *pData,
    size_t             len
)
{
    if (pDev == NULL)
    {
        return false;
    }

    bool bLastFull = false;
    while ((len > 0U) || bLastFull)
    {
        if (pDev->platform.nowMs != NULL)
        {
            const uint32_t start = pDev->platform.nowMs(pDev->platform.pCtx);
            while (pDev->bTxBusy)
            {
                if ((pDev->platform.nowMs(pDev->platform.pCtx) - start) >=
                    CDC_WRITE_TIMEOUT_MS)
                {
                    return false;
                }
            }
        }
        else if (pDev->bTxBusy)
        {
            return false;
        }
        if (!pDev->bConfigured || pDev->bSuspended)
        {
            return false;
        }
        const uint32_t n =
            (len > CDC_BULK_SIZE) ? CDC_BULK_SIZE : (uint32_t)len;
        if (pDev->platform.irqEnable != NULL)
        {
            pDev->platform.irqEnable(pDev->platform.pCtx, false);
        }
        pDev->bTxBusy = true;
        s_sendPacket(pDev, CDC_EP_DATA, pData, n);
        if (pDev->platform.irqEnable != NULL)
        {
            pDev->platform.irqEnable(pDev->platform.pCtx, true);
        }
        bLastFull  = (n == CDC_BULK_SIZE) && (len == n);
        pData     += n;
        len       -= n;
    }
    return true;
}

uint32_t
embrLiteDwc2CdcBaud
(
    const embrLiteDwc2Cdc_t *pDev
)
{
    if (pDev == NULL)
    {
        return 0U;
    }
    return embrHalAtomicReadU32Le(pDev->lineCoding);
}

bool
embrLiteDwc2CdcDtr
(
    const embrLiteDwc2Cdc_t *pDev
)
{
    return (pDev != NULL) && embrHalAtomicLoadBoolAcq(&pDev->bStarted) &&
           embrHalAtomicLoadBoolAcq(&pDev->bDtr);
}

bool
embrLiteDwc2CdcTakeTouch
(
    embrLiteDwc2Cdc_t *pDev
)
{
    if (pDev == NULL)
    {
        return false;
    }
    if (pDev->platform.irqEnable != NULL)
    {
        pDev->platform.irqEnable(pDev->platform.pCtx, false);
    }
    const bool bTouch = pDev->bTouch;
    pDev->bTouch      = false;
    if (pDev->platform.irqEnable != NULL)
    {
        pDev->platform.irqEnable(pDev->platform.pCtx, true);
    }
    return bTouch;
}

void
embrLiteDwc2CdcStop
(
    embrLiteDwc2Cdc_t *pDev
)
{
    if (pDev == NULL || !pDev->bStarted)
    {
        return;
    }
    uint32_t dctl =
        s_dwc2RegRead(pDev->cfg.baseAddr, &pDev->platform, DWC2_DCTL);
    s_dwc2RegWrite(
        pDev->cfg.baseAddr, &pDev->platform, DWC2_DCTL, dctl | DWC2_DCTL_SDIS
    );
    s_dwc2DelayMs(&pDev->platform, 5U);
    if (pDev->platform.irqEnable != NULL)
    {
        pDev->platform.irqEnable(pDev->platform.pCtx, false);
    }
    pDev->bStarted = false;
}
