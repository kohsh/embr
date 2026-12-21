/**
 * @file usb_cdc.c
 * @ingroup embr_lite_stm32g4
 * @brief Bare-metal CDC-ACM serial port on STM32G4 RM0440 §48 `USB_FS`
 *        (`0x40005C00` + `0x40006000` 1 KB PMA SRAM, `USB->BCDR |= USB_BCDR_DPPU`).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/atomic.h>
#include <embr/lite/stm32g4/chip.h>
#include <embr/lite/stm32g4/clock.h>
#include <embr/lite/stm32g4/usb_cdc.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Private Macros ====================================================== */

#define CDC_EP0_SIZE         (64U)
#define CDC_BULK_SIZE        (64U)
#define CDC_NOTIFY_SIZE      (8U)
#define CDC_EP_DATA          (1U)
#define CDC_EP_NOTIFY        (2U)
#define CDC_WRITE_TIMEOUT_MS (50U)
#define CDC_TOUCH_BAUD       (1200U)
#define CDC_RX_RING_SIZE     (2048U)
#define CDC_RX_RING_MASK     (CDC_RX_RING_SIZE - 1U)

/* PMA offsets (BTABLE at 0x0000 for EP0..EP3 = 32 bytes; buffers start at 0x40). */
#define PMA_EP0_RX_ADDR (0x0040U)
#define PMA_EP0_TX_ADDR (0x0080U)
#define PMA_EP1_RX_ADDR (0x00C0U)
#define PMA_EP1_TX_ADDR (0x0100U)
#define PMA_EP2_TX_ADDR (0x0140U)
/* BL_SIZE=1 (32 B blocks), NUM_BLOCK=1 => (1+1)*32 = 64 bytes. */
#define PMA_COUNT_RX_64 (0x8400U)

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

/* ==== Private Types ======================================================= */

typedef enum usbEp0State
{
    USB_EP0_IDLE = 0,
    USB_EP0_DATA_IN,
    USB_EP0_DATA_OUT,
    USB_EP0_STATUS_IN,
    USB_EP0_STATUS_OUT,
} usbEp0State_t;

typedef struct usbBtableEntry
{
    volatile uint16_t addrTx;
    volatile uint16_t countTx;
    volatile uint16_t addrRx;
    volatile uint16_t countRx;
} usbBtableEntry_t;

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

/* ==== Private Variables =================================================== */

static const embrLiteUsbIdentity_t *s_pIdentity = NULL;
static uint8_t                      s_deviceDesc[18];
static uint8_t                      s_ep0Buf[64];
static uint8_t                      s_setup[8];
static const uint8_t               *s_pEp0Tx      = NULL;
static uint16_t                     s_ep0TxLeft   = 0U;
static bool                         s_bEp0Zlp     = false;
static usbEp0State_t                s_ep0State    = USB_EP0_IDLE;
static uint8_t                      s_pendingAddr = 0U;
static uint8_t                      s_lineCoding[7];
static volatile uint32_t            s_baud        = 115200U;
static volatile bool                s_bDtr        = false;
static volatile bool                s_bTouch      = false;
static volatile bool                s_bConfigured = false;
static volatile bool                s_bSuspended  = false;
static volatile bool                s_bTxBusy     = false;
static volatile bool                s_bRxPaused   = false;
static bool                         s_bStarted    = false;

static uint8_t           s_rxRing[CDC_RX_RING_SIZE];
static volatile uint32_t s_rxHead = 0U;
static volatile uint32_t s_rxTail = 0U;

/* ==== Private Function Implementations ==================================== */

static volatile uint16_t *
usbEpReg
(
    uint8_t ep
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    return (volatile uint16_t *)(USB_BASE + ((uint32_t)ep * 4UL));
}

static usbBtableEntry_t *
usbBtable
(
    uint8_t ep
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    return (usbBtableEntry_t *)(USB_PMAADDR + ((uint32_t)ep * 8UL));
}

static void
pmaWrite
(
    uint16_t       pmaAddr,
    const uint8_t *pSrc,
    uint16_t       len
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    volatile uint16_t *pDst = (volatile uint16_t *)(USB_PMAADDR + pmaAddr);
    const uint16_t     n    = (uint16_t)((len + 1U) >> 1U);
    for (uint16_t i = 0U; i < n; ++i)
    {
        const uint16_t lo = pSrc[2U * i];
        const uint16_t hi =
            (((2U * i) + 1U) < len) ? (uint16_t)pSrc[(2U * i) + 1U] : 0U;
        pDst[i] = (uint16_t)(lo | (hi << 8U));
    }
}

static void
pmaRead
(
    uint16_t pmaAddr,
    uint8_t *pDst,
    uint16_t len
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    const volatile uint16_t *pSrc =
        (const volatile uint16_t *)(USB_PMAADDR + pmaAddr);
    const uint16_t n = (uint16_t)(len >> 1U);
    for (uint16_t i = 0U; i < n; ++i)
    {
        const uint16_t w    = pSrc[i];
        pDst[2U * i]        = (uint8_t)(w & 0xFFU);
        pDst[(2U * i) + 1U] = (uint8_t)(w >> 8U);
    }
    if ((len & 1U) != 0U)
    {
        pDst[len - 1U] = (uint8_t)(pSrc[n] & 0xFFU);
    }
}

static void
epSetTxStatus
(
    uint8_t  ep,
    uint16_t status
)
{
    volatile uint16_t *pReg = usbEpReg(ep);
    const uint16_t     cur  = *pReg;
    const uint16_t     val  = (uint16_t)((cur & USB_EPTX_DTOGMASK) ^ status) |
                              USB_EP_CTR_RX | USB_EP_CTR_TX;
    *pReg                   = val;
}

static void
epSetRxStatus
(
    uint8_t  ep,
    uint16_t status
)
{
    volatile uint16_t *pReg = usbEpReg(ep);
    const uint16_t     cur  = *pReg;
    const uint16_t     val  = (uint16_t)((cur & USB_EPRX_DTOGMASK) ^ status) |
                              USB_EP_CTR_RX | USB_EP_CTR_TX;
    *pReg                   = val;
}

static void
epClearCtrRx
(
    uint8_t ep
)
{
    volatile uint16_t *pReg = usbEpReg(ep);
    const uint16_t     cur  = *pReg;
    *pReg = (uint16_t)((cur & USB_EPREG_MASK) & (uint16_t)~USB_EP_CTR_RX) |
            USB_EP_CTR_TX;
}

static void
epClearCtrTx
(
    uint8_t ep
)
{
    volatile uint16_t *pReg = usbEpReg(ep);
    const uint16_t     cur  = *pReg;
    *pReg = (uint16_t)((cur & USB_EPREG_MASK) & (uint16_t)~USB_EP_CTR_TX) |
            USB_EP_CTR_RX;
}

static void
epInit
(
    uint8_t  ep,
    uint16_t epType,
    uint16_t addrTx,
    uint16_t addrRx,
    uint16_t statTx,
    uint16_t statRx
)
{
    usbBtableEntry_t *pBt = usbBtable(ep);
    pBt->addrTx           = addrTx;
    pBt->countTx          = 0U;
    pBt->addrRx           = addrRx;
    pBt->countRx          = (addrRx != 0U) ? PMA_COUNT_RX_64 : 0U;

    volatile uint16_t *pReg = usbEpReg(ep);
    const uint16_t     cur  = *pReg;
    const uint16_t     base =
        (uint16_t)(ep | epType | USB_EP_CTR_RX | USB_EP_CTR_TX);
    const uint16_t dtog  = (uint16_t)(cur & (USB_EP_DTOG_TX | USB_EP_DTOG_RX));
    const uint16_t txTog = (uint16_t)((cur & USB_EPTX_STAT) ^ statTx);
    const uint16_t rxTog = (uint16_t)((cur & USB_EPRX_STAT) ^ statRx);
    *pReg                = (uint16_t)(base | dtog | txTog | rxTog);
}

static void
ep0SendPacket
(
    const uint8_t *pData,
    uint16_t       len
)
{
    if ((pData != NULL) && (len > 0U))
    {
        pmaWrite(PMA_EP0_TX_ADDR, pData, len);
    }
    usbBtable(0U)->countTx = len;
    epSetTxStatus(0U, USB_EP_TX_VALID);
}

static void
ep0SendNext
(
    void
)
{
    const uint16_t n =
        (s_ep0TxLeft > CDC_EP0_SIZE) ? CDC_EP0_SIZE : s_ep0TxLeft;
    if (n < CDC_EP0_SIZE)
    {
        s_bEp0Zlp = false;
    }
    ep0SendPacket(s_pEp0Tx, n);
    s_pEp0Tx    += n;
    s_ep0TxLeft  = (uint16_t)(s_ep0TxLeft - n);
}

static void
ep0Send
(
    const uint8_t *pData,
    uint16_t       len
)
{
    const uint16_t wLength =
        (uint16_t)((uint32_t)s_setup[6] | ((uint32_t)s_setup[7] << 8U));
    if (len > wLength)
    {
        len = wLength;
    }
    s_pEp0Tx    = pData;
    s_ep0TxLeft = len;
    s_bEp0Zlp   = (len < wLength) && ((len % CDC_EP0_SIZE) == 0U);
    s_ep0State  = USB_EP0_DATA_IN;
    ep0SendNext();
}

static void
ep0StatusIn
(
    void
)
{
    s_ep0State = USB_EP0_STATUS_IN;
    ep0SendPacket(NULL, 0U);
}

static void
ep0Stall
(
    void
)
{
    epSetTxStatus(0U, USB_EP_TX_STALL);
    epSetRxStatus(0U, USB_EP_RX_STALL);
    s_ep0State = USB_EP0_IDLE;
}

static uint16_t
buildStringDesc
(
    const char *pText
)
{
    uint16_t n = 0U;
    while ((pText != NULL) && (pText[n] != '\0') &&
           (n < ((CDC_EP0_SIZE / 2U) - 1U)))
    {
        s_ep0Buf[2U + (2U * n)]  = (uint8_t)pText[n];
        s_ep0Buf[3U + (2U * n)]  = 0U;
        n                       += 1U;
    }
    s_ep0Buf[0] = (uint8_t)(2U + (2U * n));
    s_ep0Buf[1] = USB_DESC_STRING;
    return s_ep0Buf[0];
}

static uint16_t
buildSerialDesc
(
    void
)
{
    static const char kHex[] = "0123456789ABCDEF";
    uint8_t           uidBytes[12];
    embrLiteChipUid(uidBytes);
    char        text[32];
    uint16_t    n    = 0U;
    const char *pPre = s_pIdentity->pSerialPrefix;
    while ((pPre != NULL) && (pPre[n] != '\0') && (n < 19U))
    {
        text[n]  = pPre[n];
        n       += 1U;
    }
    for (uint16_t i = 0U; i < 6U; ++i)
    {
        const uint8_t b = uidBytes[i];
        text[n++]       = kHex[(b >> 4U) & 0xFU];
        text[n++]       = kHex[b & 0xFU];
    }
    text[n] = '\0';
    return buildStringDesc(text);
}

static void
buildDeviceDesc
(
    void
)
{
    const uint8_t desc[18] = {
        18U,
        USB_DESC_DEVICE,
        0x00U,
        0x02U,
        0x02U,
        0x02U,
        0x00U,
        CDC_EP0_SIZE,
        (uint8_t)(s_pIdentity->vid & 0xFFU),
        (uint8_t)(s_pIdentity->vid >> 8U),
        (uint8_t)(s_pIdentity->pid & 0xFFU),
        (uint8_t)(s_pIdentity->pid >> 8U),
        (uint8_t)(s_pIdentity->bcdDevice & 0xFFU),
        (uint8_t)(s_pIdentity->bcdDevice >> 8U),
        1U,
        2U,
        3U,
        1U,
    };
    (void)memcpy(s_deviceDesc, desc, sizeof(s_deviceDesc));
}

static void
handleGetDescriptor
(
    void
)
{
    const uint8_t type  = s_setup[3];
    const uint8_t index = s_setup[2];
    if (type == USB_DESC_DEVICE)
    {
        ep0Send(s_deviceDesc, sizeof(s_deviceDesc));
    }
    else if (type == USB_DESC_CONFIG)
    {
        ep0Send(kConfigDesc, sizeof(kConfigDesc));
    }
    else if (type == USB_DESC_STRING)
    {
        if (index == 0U)
        {
            ep0Send(kLangIdDesc, sizeof(kLangIdDesc));
        }
        else if (index == 1U)
        {
            ep0Send(s_ep0Buf, buildStringDesc(s_pIdentity->pManufacturer));
        }
        else if (index == 2U)
        {
            ep0Send(s_ep0Buf, buildStringDesc(s_pIdentity->pProduct));
        }
        else if (index == 3U)
        {
            ep0Send(s_ep0Buf, buildSerialDesc());
        }
        else
        {
            ep0Stall();
        }
    }
    else
    {
        ep0Stall();
    }
}

static void
handleSetup
(
    void
)
{
    const uint8_t  bmRequestType = s_setup[0];
    const uint8_t  bRequest      = s_setup[1];
    const uint16_t wValue =
        (uint16_t)((uint32_t)s_setup[2] | ((uint32_t)s_setup[3] << 8U));
    const uint16_t wLength =
        (uint16_t)((uint32_t)s_setup[6] | ((uint32_t)s_setup[7] << 8U));

    if ((bmRequestType & USB_REQ_TYPE_MASK) == USB_REQ_TYPE_CLASS)
    {
        if (bRequest == CDC_REQ_SET_LINE_CODING)
        {
            if (wLength != 7U)
            {
                ep0Stall();
                return;
            }
            s_ep0State = USB_EP0_DATA_OUT;
            epSetRxStatus(0U, USB_EP_RX_VALID);
            return;
        }
        if (bRequest == CDC_REQ_GET_LINE_CODING)
        {
            ep0Send(s_lineCoding, sizeof(s_lineCoding));
            return;
        }
        if (bRequest == CDC_REQ_SET_CONTROL_LINE_STATE)
        {
            const bool bDtr = (wValue & 1U) != 0U;
            if (s_bDtr && !bDtr && (s_baud == CDC_TOUCH_BAUD))
            {
                s_bTouch = true;
            }
            s_bDtr = bDtr;
            ep0StatusIn();
            return;
        }
        ep0Stall();
        return;
    }

    switch (bRequest)
    {
        case USB_REQ_SET_ADDRESS:
            s_pendingAddr = (uint8_t)(wValue & 0x7FU);
            ep0StatusIn();
            break;
        case USB_REQ_GET_DESCRIPTOR: handleGetDescriptor(); break;
        case USB_REQ_SET_CONFIGURATION:
            if (wValue == 1U)
            {
                epInit(
                    CDC_EP_DATA, USB_EP_BULK, PMA_EP1_TX_ADDR, PMA_EP1_RX_ADDR,
                    USB_EP_TX_NAK, USB_EP_RX_VALID
                );
                epInit(
                    CDC_EP_NOTIFY, USB_EP_INTERRUPT, PMA_EP2_TX_ADDR, 0U,
                    USB_EP_TX_NAK, USB_EP_RX_DIS
                );
                s_bConfigured = true;
                s_bTxBusy     = false;
                s_bRxPaused   = false;
                ep0StatusIn();
            }
            else if (wValue == 0U)
            {
                s_bConfigured = false;
                ep0StatusIn();
            }
            else
            {
                ep0Stall();
            }
            break;
        case USB_REQ_GET_CONFIGURATION:
            s_ep0Buf[0] = s_bConfigured ? 1U : 0U;
            ep0Send(s_ep0Buf, 1U);
            break;
        case USB_REQ_GET_STATUS:
            s_ep0Buf[0] = 0U;
            s_ep0Buf[1] = 0U;
            ep0Send(s_ep0Buf, 2U);
            break;
        case USB_REQ_GET_INTERFACE:
            s_ep0Buf[0] = 0U;
            ep0Send(s_ep0Buf, 1U);
            break;
        default: ep0Stall(); break;
    }
}

static void
handleEp0Rx
(
    bool     bSetup,
    uint16_t count
)
{
    if (bSetup)
    {
        pmaRead(PMA_EP0_RX_ADDR, s_setup, 8U);
        epClearCtrRx(0U);
        handleSetup();
        return;
    }

    if ((s_ep0State == USB_EP0_DATA_OUT) && (count == 7U))
    {
        pmaRead(PMA_EP0_RX_ADDR, s_lineCoding, 7U);
        epClearCtrRx(0U);
        const uint32_t baud = (uint32_t)s_lineCoding[0] |
                              ((uint32_t)s_lineCoding[1] << 8U) |
                              ((uint32_t)s_lineCoding[2] << 16U) |
                              ((uint32_t)s_lineCoding[3] << 24U);
        embrHalAtomicStoreU32Rel(&s_baud, baud);
        ep0StatusIn();
        return;
    }

    epClearCtrRx(0U);
    if (s_ep0State == USB_EP0_STATUS_OUT)
    {
        s_ep0State = USB_EP0_IDLE;
    }
    epSetRxStatus(0U, USB_EP_RX_VALID);
}

static void
handleEp0Tx
(
    void
)
{
    epClearCtrTx(0U);
    if (s_ep0State == USB_EP0_DATA_IN)
    {
        if (s_ep0TxLeft > 0U)
        {
            ep0SendNext();
        }
        else if (s_bEp0Zlp)
        {
            s_bEp0Zlp = false;
            ep0SendPacket(NULL, 0U);
        }
        else
        {
            s_ep0State = USB_EP0_STATUS_OUT;
            epSetRxStatus(0U, USB_EP_RX_VALID);
        }
    }
    else if (s_ep0State == USB_EP0_STATUS_IN)
    {
        if (s_pendingAddr != 0U)
        {
            USB->DADDR    = (uint16_t)(USB_DADDR_EF | s_pendingAddr);
            s_pendingAddr = 0U;
        }
        s_ep0State = USB_EP0_IDLE;
        epSetRxStatus(0U, USB_EP_RX_VALID);
    }
}

static uint32_t
rxRingFree
(
    void
)
{
    const uint32_t head = embrHalAtomicLoadU32Acq(&s_rxHead);
    const uint32_t tail = embrHalAtomicLoadU32Acq(&s_rxTail);
    const uint32_t used = (head - tail) & CDC_RX_RING_MASK;
    return (CDC_RX_RING_SIZE - 1U) - used;
}

static void
handleEp1Rx
(
    uint16_t count
)
{
    uint8_t pkt[CDC_BULK_SIZE];
    if (count > CDC_BULK_SIZE)
    {
        count = CDC_BULK_SIZE;
    }
    if (count > 0U)
    {
        pmaRead(PMA_EP1_RX_ADDR, pkt, count);
    }
    epClearCtrRx(CDC_EP_DATA);

    uint32_t       head = s_rxHead;
    const uint32_t tail = embrHalAtomicLoadU32Acq(&s_rxTail);
    for (uint16_t i = 0U; i < count; ++i)
    {
        const uint32_t next = (head + 1U) & CDC_RX_RING_MASK;
        if (next != tail)
        {
            s_rxRing[head] = pkt[i];
            head           = next;
        }
    }
    embrHalAtomicStoreU32Rel(&s_rxHead, head);

    if (rxRingFree() >= CDC_BULK_SIZE)
    {
        epSetRxStatus(CDC_EP_DATA, USB_EP_RX_VALID);
    }
    else
    {
        s_bRxPaused = true;
    }
}

static void
handleBusReset
(
    void
)
{
    USB->BTABLE   = 0U;
    s_bConfigured = false;
    s_bSuspended  = false;
    s_bTxBusy     = false;
    s_bRxPaused   = false;
    s_pendingAddr = 0U;
    s_ep0State    = USB_EP0_IDLE;
    embrHalAtomicStoreU32Rel(&s_baud, 115200U);
    s_bDtr = false;
    (void)memcpy(s_lineCoding, kDefaultLineCoding, sizeof(s_lineCoding));

    epInit(
        0U, USB_EP_CONTROL, PMA_EP0_TX_ADDR, PMA_EP0_RX_ADDR, USB_EP_TX_NAK,
        USB_EP_RX_VALID
    );
    USB->DADDR = USB_DADDR_EF;
}

/* ==== Interrupt Handlers ================================================== */

void USB_LP_IRQHandler(void);

void
USB_LP_IRQHandler
(
    void
)
{
    uint16_t istr = USB->ISTR;

    if ((istr & USB_ISTR_RESET) != 0U)
    {
        USB->ISTR = (uint16_t)~USB_ISTR_RESET;
        handleBusReset();
    }

    if ((istr & USB_ISTR_SUSP) != 0U)
    {
        USB->ISTR     = (uint16_t)~USB_ISTR_SUSP;
        s_bSuspended  = true;
        USB->CNTR    |= USB_CNTR_FSUSP;
    }

    if ((istr & USB_ISTR_WKUP) != 0U)
    {
        USB->ISTR     = (uint16_t)~USB_ISTR_WKUP;
        USB->CNTR    &= (uint16_t)~USB_CNTR_FSUSP;
        s_bSuspended  = false;
    }

    while (((istr = USB->ISTR) & USB_ISTR_CTR) != 0U)
    {
        const uint8_t  ep    = (uint8_t)(istr & USB_ISTR_EP_ID);
        const uint16_t epVal = *usbEpReg(ep);

        if ((epVal & USB_EP_CTR_RX) != 0U)
        {
            const uint16_t rxCount = usbBtable(ep)->countRx & 0x3FFU;
            if (ep == 0U)
            {
                handleEp0Rx((epVal & USB_EP_SETUP) != 0U, rxCount);
            }
            else if (ep == CDC_EP_DATA)
            {
                handleEp1Rx(rxCount);
            }
            else
            {
                epClearCtrRx(ep);
            }
        }

        if ((epVal & USB_EP_CTR_TX) != 0U)
        {
            if (ep == 0U)
            {
                handleEp0Tx();
            }
            else if (ep == CDC_EP_DATA)
            {
                epClearCtrTx(CDC_EP_DATA);
                s_bTxBusy = false;
            }
            else
            {
                epClearCtrTx(ep);
            }
        }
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
    if (pUsb == NULL || pIdentity == NULL)
    {
        return false;
    }

    s_pIdentity   = pIdentity;
    s_rxHead      = 0U;
    s_rxTail      = 0U;
    s_bConfigured = false;
    s_bSuspended  = false;
    s_bTxBusy     = false;
    s_bRxPaused   = false;
    s_bDtr        = false;
    s_bTouch      = false;
    embrHalAtomicStoreU32Rel(&s_baud, 115200U);
    (void)memcpy(s_lineCoding, kDefaultLineCoding, sizeof(s_lineCoding));
    buildDeviceDesc();

    RCC->APB1ENR1 |= RCC_APB1ENR1_USBEN;
    (void)RCC->APB1ENR1;

    /* Power up transceiver while holding USB reset, then release FRES. */
    USB->CNTR = USB_CNTR_FRES;
    embrLiteClockDelayMs(1U);
    USB->CNTR   = 0U;
    USB->ISTR   = 0U;
    USB->BTABLE = 0U;
    USB->CNTR =
        USB_CNTR_CTRM | USB_CNTR_RESETM | USB_CNTR_SUSPM | USB_CNTR_WKUPM;

    NVIC_SetPriority(USB_LP_IRQn, pUsb->irqPriority);
    NVIC_EnableIRQ(USB_LP_IRQn);

    USB->BCDR  |= USB_BCDR_DPPU;
    s_bStarted  = true;
    return true;
}

size_t
embrLiteUsbRead
(
    uint8_t *pDst,
    size_t   maxLen
)
{
    if (pDst == NULL || maxLen == 0U)
    {
        return 0U;
    }
    size_t         n    = 0U;
    uint32_t       tail = s_rxTail;
    const uint32_t head = embrHalAtomicLoadU32Acq(&s_rxHead);
    while ((n < maxLen) && (tail != head))
    {
        pDst[n++] = s_rxRing[tail];
        tail      = (tail + 1U) & CDC_RX_RING_MASK;
    }
    embrHalAtomicStoreU32Rel(&s_rxTail, tail);
    if (s_bRxPaused && (rxRingFree() >= CDC_BULK_SIZE))
    {
        NVIC_DisableIRQ(USB_LP_IRQn);
        if (s_bRxPaused && (rxRingFree() >= CDC_BULK_SIZE))
        {
            s_bRxPaused = false;
            epSetRxStatus(CDC_EP_DATA, USB_EP_RX_VALID);
        }
        NVIC_EnableIRQ(USB_LP_IRQn);
    }
    return n;
}

bool
embrLiteUsbWrite
(
    const uint8_t *pData,
    size_t         len
)
{
    if ((pData == NULL && len > 0U) || !s_bConfigured || s_bSuspended)
    {
        return false;
    }
    size_t off = 0U;
    while (off < len)
    {
        const uint16_t chunk = ((len - off) > CDC_BULK_SIZE)
                                   ? CDC_BULK_SIZE
                                   : (uint16_t)(len - off);
        NVIC_DisableIRQ(USB_LP_IRQn);
        if (!s_bConfigured || s_bSuspended)
        {
            NVIC_EnableIRQ(USB_LP_IRQn);
            return false;
        }
        s_bTxBusy = true;
        pmaWrite(PMA_EP1_TX_ADDR, &pData[off], chunk);
        usbBtable(CDC_EP_DATA)->countTx = chunk;
        epSetTxStatus(CDC_EP_DATA, USB_EP_TX_VALID);
        NVIC_EnableIRQ(USB_LP_IRQn);

        const uint32_t start = embrLiteClockNowMs();
        while (s_bTxBusy)
        {
            if (!s_bConfigured || s_bSuspended ||
                ((uint32_t)(embrLiteClockNowMs() - start) >=
                 CDC_WRITE_TIMEOUT_MS))
            {
                NVIC_DisableIRQ(USB_LP_IRQn);
                s_bTxBusy = false;
                NVIC_EnableIRQ(USB_LP_IRQn);
                return false;
            }
        }
        off += chunk;
    }
    return true;
}

uint32_t
embrLiteUsbBaud
(
    void
)
{
    return embrHalAtomicLoadU32Acq(&s_baud);
}

bool
embrLiteUsbDtr
(
    void
)
{
    return s_bDtr;
}

bool
embrLiteUsbTakeTouch
(
    void
)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();
    const bool bTouch = s_bTouch;
    s_bTouch          = false;
    __set_PRIMASK(primask);
    return bTouch;
}

void
embrLiteUsbStop
(
    void
)
{
    if (!s_bStarted)
    {
        return;
    }
    NVIC_DisableIRQ(USB_LP_IRQn);
    USB->BCDR      &= (uint16_t)~USB_BCDR_DPPU;
    USB->CNTR       = USB_CNTR_FRES | USB_CNTR_PDWN;
    RCC->APB1RSTR1 |= RCC_APB1RSTR1_USBRST;
    RCC->APB1RSTR1 &= ~RCC_APB1RSTR1_USBRST;
    s_bConfigured   = false;
    s_bStarted      = false;
}
