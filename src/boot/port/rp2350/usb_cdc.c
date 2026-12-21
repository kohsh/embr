/**
 * @file usb_cdc.c
 * @ingroup embr_boot_port_rp2350
 * @brief Bare-metal RP2350 `usbctrl_hw` + 4 KB `usbctrl_dpram` CDC-ACM driver
 *        for Embr Boot and reference test apps.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/rp2350/platform.h>
#include <embr/hal/atomic.h>
#include <embr/hal/mmio.h>

/* ==== System Includes ===================================================== */
#include <hardware/irq.h>
#include <hardware/regs/usb.h>
#include <hardware/resets.h>
#include <hardware/structs/usb.h>
#include <hardware/sync.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Private Macros ====================================================== */

#define CDC_EP0_SIZE     64U
#define CDC_BULK_SIZE    64U
#define CDC_NOTIFY_SIZE  8U
#define CDC_RX_RING_SIZE 512U
#define CDC_RX_RING_MASK (CDC_RX_RING_SIZE - 1U)
#define CDC_EP_DATA      1U
#define CDC_EP_NOTIFY    2U
#define CDC_TOUCH_BAUD   1200UL
#define CDC_WRITE_TMO_MS 200U

#define DPRAM_EP1_OUT_OFF 0x0180U
#define DPRAM_EP1_IN_OFF  0x01C0U
#define DPRAM_EP2_IN_OFF  0x0200U

#define USB_REQ_TYPE_MASK         0x60U
#define USB_REQ_TYPE_CLASS        0x20U
#define USB_REQ_GET_STATUS        0x00U
#define USB_REQ_CLEAR_FEATURE     0x01U
#define USB_REQ_SET_ADDRESS       0x05U
#define USB_REQ_GET_DESCRIPTOR    0x06U
#define USB_REQ_GET_CONFIGURATION 0x08U
#define USB_REQ_SET_CONFIGURATION 0x09U
#define USB_REQ_GET_INTERFACE     0x0AU
#define USB_DESC_DEVICE           0x01U
#define USB_DESC_CONFIG           0x02U
#define USB_DESC_STRING           0x03U

#define CDC_REQ_SET_LINE_CODING        0x20U
#define CDC_REQ_GET_LINE_CODING        0x21U
#define CDC_REQ_SET_CONTROL_LINE_STATE 0x22U

/* ==== Private Types ======================================================= */

typedef enum ep0State
{
    EP0_IDLE = 0,
    EP0_DATA_IN,
    EP0_STATUS_OUT,
    EP0_DATA_OUT,
    EP0_STATUS_IN,
} ep0State_t;

/* ==== Private Constants =================================================== */

static const uint8_t kLangIdDesc[4] = {4U, USB_DESC_STRING, 0x09U, 0x04U};

static const uint8_t kDefaultLineCoding[7] = {
    0x00U, 0xC2U, 0x01U, 0x00U, /* 115200 8N1 */
    0x00U, 0x00U, 0x08U,
};

static const uint8_t kConfigDesc[67] = {
    9U,
    USB_DESC_CONFIG,
    67U,
    0U,
    2U,
    1U,
    0U,
    0x80U,
    250U,
    9U,
    0x04U,
    0U,
    0U,
    1U,
    0x02U,
    0x02U,
    0x01U,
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
    0x05U,
    0x82U,
    0x03U,
    CDC_NOTIFY_SIZE,
    0U,
    16U,
    9U,
    0x04U,
    1U,
    0U,
    2U,
    0x0AU,
    0x00U,
    0x00U,
    0U,
    7U,
    0x05U,
    0x01U,
    0x02U,
    CDC_BULK_SIZE,
    0U,
    0U,
    7U,
    0x05U,
    0x81U,
    0x02U,
    CDC_BULK_SIZE,
    0U,
    0U,
};

/* ==== Private Variables =================================================== */

static const embrLiteUsbIdentity_t *s_pIdentity = NULL;

static uint8_t s_deviceDesc[18];
static uint8_t s_ep0Buf[96];
static uint8_t s_setup[8];
static uint8_t s_lineCoding[7];

static volatile ep0State_t s_ep0State    = EP0_IDLE;
static const uint8_t      *s_ep0TxPtr    = NULL;
static uint16_t            s_ep0TxLeft   = 0U;
static bool                s_bEp0Zlp     = false;
static uint8_t             s_pendingAddr = 0U;
static bool                s_bAddrPend   = false;
static uint8_t             s_ep0InPid    = 1U;
static uint8_t             s_ep0OutPid   = 1U;
static uint8_t             s_ep1InPid    = 0U;
static uint8_t             s_ep1OutPid   = 0U;

static volatile bool     s_bConfigured = false;
static volatile bool     s_bSuspended  = false;
static volatile bool     s_bTxBusy     = false;
static volatile bool     s_bRxPaused   = false;
static volatile bool     s_bDtr        = false;
static volatile bool     s_bTouch      = false;
static volatile uint32_t s_baud        = 115200UL;
static bool              s_bStarted    = false;

static uint8_t           s_rxRing[CDC_RX_RING_SIZE];
static volatile uint32_t s_rxHead = 0U;
static volatile uint32_t s_rxTail = 0U;

/* ==== Private Function Implementations ==================================== */

static void
writeBufCtrl
(
    volatile uint32_t *pReg,
    uint32_t           val
)
{
    *pReg = val & ~USB_BUF_CTRL_AVAIL;
    __dmb();
    *pReg = val;
}

static void
armEp0Out
(
    void
)
{
    const uint32_t pid =
        (s_ep0OutPid != 0U) ? USB_BUF_CTRL_DATA1_PID : USB_BUF_CTRL_DATA0_PID;
    s_ep0OutPid ^= 1U;
    writeBufCtrl(
        &usb_dpram->ep_buf_ctrl[0].out, CDC_EP0_SIZE | pid | USB_BUF_CTRL_AVAIL
    );
}

static void
armEp1Out
(
    void
)
{
    const uint32_t pid =
        (s_ep1OutPid != 0U) ? USB_BUF_CTRL_DATA1_PID : USB_BUF_CTRL_DATA0_PID;
    s_ep1OutPid ^= 1U;
    writeBufCtrl(
        &usb_dpram->ep_buf_ctrl[CDC_EP_DATA].out,
        CDC_BULK_SIZE | pid | USB_BUF_CTRL_AVAIL
    );
}

static void
ep0SendPacket
(
    const uint8_t *pData,
    uint16_t       len
)
{
    for (uint16_t i = 0U; i < len; ++i)
    {
        usb_dpram->ep0_buf_a[i] = pData[i];
    }
    const uint32_t pid =
        (s_ep0InPid != 0U) ? USB_BUF_CTRL_DATA1_PID : USB_BUF_CTRL_DATA0_PID;
    s_ep0InPid ^= 1U;
    writeBufCtrl(
        &usb_dpram->ep_buf_ctrl[0].in,
        (uint32_t)len | USB_BUF_CTRL_FULL | pid | USB_BUF_CTRL_AVAIL
    );
}

static void
ep0SendNext
(
    void
)
{
    const uint16_t chunk =
        (s_ep0TxLeft > CDC_EP0_SIZE) ? CDC_EP0_SIZE : s_ep0TxLeft;
    ep0SendPacket(s_ep0TxPtr, chunk);
    s_ep0TxPtr  += chunk;
    s_ep0TxLeft -= chunk;
}

static void
ep0Send
(
    const uint8_t *pData,
    uint16_t       len
)
{
    const uint16_t reqLen =
        (uint16_t)((uint32_t)s_setup[6] | ((uint32_t)s_setup[7] << 8U));
    const uint16_t total = (len < reqLen) ? len : reqLen;
    s_ep0TxPtr           = pData;
    s_ep0TxLeft          = total;
    s_bEp0Zlp =
        (total > 0U) && (total < reqLen) && ((total % CDC_EP0_SIZE) == 0U);
    s_ep0State = EP0_DATA_IN;
    ep0SendNext();
}

static void
ep0StatusIn
(
    void
)
{
    s_ep0State = EP0_STATUS_IN;
    ep0SendPacket(NULL, 0U);
}

static void
ep0Stall
(
    void
)
{
    s_ep0State = EP0_IDLE;
    hw_set_bits(
        &usb_hw->ep_stall_arm,
        USB_EP_STALL_ARM_EP0_IN_BITS | USB_EP_STALL_ARM_EP0_OUT_BITS
    );
    usb_dpram->ep_buf_ctrl[0].in  = USB_BUF_CTRL_STALL;
    usb_dpram->ep_buf_ctrl[0].out = USB_BUF_CTRL_STALL;
}

static uint16_t
buildStringDesc
(
    const char *pStr
)
{
    const size_t rawLen = (pStr != NULL) ? strlen(pStr) : 0U;
    const size_t maxCh  = (sizeof(s_ep0Buf) - 2U) / 2U;
    const size_t len    = (rawLen > maxCh) ? maxCh : rawLen;
    s_ep0Buf[0]         = (uint8_t)(2U + (len * 2U));
    s_ep0Buf[1]         = USB_DESC_STRING;
    for (size_t i = 0U; i < len; ++i)
    {
        s_ep0Buf[2U + (i * 2U)]      = (uint8_t)pStr[i];
        s_ep0Buf[2U + (i * 2U) + 1U] = 0U;
    }
    return (uint16_t)s_ep0Buf[0];
}

static uint16_t
buildSerialDesc
(
    void
)
{
    static const char kHex[] = "0123456789ABCDEF";
    uint8_t           uid[12];
    embrLiteChipUid(uid);
    const uint32_t w0 = (uint32_t)uid[0] | ((uint32_t)uid[1] << 8U) |
                        ((uint32_t)uid[2] << 16U) | ((uint32_t)uid[3] << 24U);
    const uint32_t w1 = (uint32_t)uid[4] | ((uint32_t)uid[5] << 8U) |
                        ((uint32_t)uid[6] << 16U) | ((uint32_t)uid[7] << 24U);
    const uint32_t w2 = (uint32_t)uid[8] | ((uint32_t)uid[9] << 8U) |
                        ((uint32_t)uid[10] << 16U) | ((uint32_t)uid[11] << 24U);
    const uint32_t hi = w0 ^ (w2 << 16U) ^ (w2 >> 16U);
    const uint32_t lo = w1 ^ w2;

    char         serial[32];
    const size_t pLen = strlen(s_pIdentity->pSerialPrefix);
    const size_t nPfx = (pLen < 16U) ? pLen : 16U;
    (void)memcpy(serial, s_pIdentity->pSerialPrefix, nPfx);
    for (uint32_t i = 0U; i < 6U; ++i)
    {
        serial[nPfx + i] = kHex[(hi >> ((5U - i) * 4U)) & 0xFU];
    }
    for (uint32_t i = 0U; i < 6U; ++i)
    {
        serial[nPfx + 6U + i] = kHex[(lo >> ((5U - i) * 4U)) & 0xFU];
    }
    serial[nPfx + 12U] = '\0';
    return buildStringDesc(serial);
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
            s_ep0State = EP0_DATA_OUT;
            armEp0Out();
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
            s_bAddrPend   = true;
            ep0StatusIn();
            break;
        case USB_REQ_GET_DESCRIPTOR: handleGetDescriptor(); break;
        case USB_REQ_SET_CONFIGURATION:
            if (wValue == 1U)
            {
                s_ep1InPid  = 0U;
                s_ep1OutPid = 0U;
                usb_dpram->ep_ctrl[CDC_EP_DATA - 1U].out =
                    EP_CTRL_ENABLE_BITS | EP_CTRL_INTERRUPT_PER_BUFFER |
                    (2UL << EP_CTRL_BUFFER_TYPE_LSB) | DPRAM_EP1_OUT_OFF;
                usb_dpram->ep_ctrl[CDC_EP_DATA - 1U].in =
                    EP_CTRL_ENABLE_BITS | EP_CTRL_INTERRUPT_PER_BUFFER |
                    (2UL << EP_CTRL_BUFFER_TYPE_LSB) | DPRAM_EP1_IN_OFF;
                usb_dpram->ep_ctrl[CDC_EP_NOTIFY - 1U].in =
                    EP_CTRL_ENABLE_BITS | EP_CTRL_INTERRUPT_PER_BUFFER |
                    (3UL << EP_CTRL_BUFFER_TYPE_LSB) | DPRAM_EP2_IN_OFF;
                usb_dpram->ep_buf_ctrl[CDC_EP_DATA].in   = 0U;
                usb_dpram->ep_buf_ctrl[CDC_EP_NOTIFY].in = 0U;
                armEp1Out();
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
        case USB_REQ_CLEAR_FEATURE: ep0StatusIn(); break;
        default: ep0Stall(); break;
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
handleEp0Out
(
    uint16_t count
)
{
    if ((s_ep0State == EP0_DATA_OUT) && (count == 7U))
    {
        for (uint32_t i = 0U; i < 7U; ++i)
        {
            s_lineCoding[i] = usb_dpram->ep0_buf_a[i];
        }
        s_baud = (uint32_t)s_lineCoding[0] | ((uint32_t)s_lineCoding[1] << 8U) |
                 ((uint32_t)s_lineCoding[2] << 16U) |
                 ((uint32_t)s_lineCoding[3] << 24U);
        ep0StatusIn();
        return;
    }
    if (s_ep0State == EP0_STATUS_OUT)
    {
        s_ep0State = EP0_IDLE;
    }
}

static void
handleEp0In
(
    void
)
{
    if (s_ep0State == EP0_DATA_IN)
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
            s_ep0State = EP0_STATUS_OUT;
            armEp0Out();
        }
    }
    else if (s_ep0State == EP0_STATUS_IN)
    {
        if (s_bAddrPend)
        {
            usb_hw->dev_addr_ctrl = s_pendingAddr;
            s_bAddrPend           = false;
        }
        s_ep0State = EP0_IDLE;
    }
}

static void
handleEp1Out
(
    uint16_t count
)
{
    if (count > CDC_BULK_SIZE)
    {
        count = CDC_BULK_SIZE;
    }
    const volatile uint8_t *pSrc =
        (const volatile uint8_t *)usb_dpram + DPRAM_EP1_OUT_OFF;
    uint32_t       head = s_rxHead;
    const uint32_t tail = embrHalAtomicLoadU32Acq(&s_rxTail);
    for (uint16_t i = 0U; i < count; ++i)
    {
        const uint32_t next = (head + 1U) & CDC_RX_RING_MASK;
        if (next != tail)
        {
            s_rxRing[head] = pSrc[i];
            head           = next;
        }
    }
    embrHalAtomicStoreU32Rel(&s_rxHead, head);
    if (rxRingFree() >= CDC_BULK_SIZE)
    {
        armEp1Out();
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
    usb_hw->dev_addr_ctrl = 0U;
    s_bConfigured         = false;
    s_bSuspended          = false;
    s_bTxBusy             = false;
    s_bRxPaused           = false;
    s_pendingAddr         = 0U;
    s_bAddrPend           = false;
    s_ep0State            = EP0_IDLE;
    s_baud                = 115200UL;
    s_bDtr                = false;
    s_ep0InPid            = 1U;
    s_ep0OutPid           = 1U;
    s_ep1InPid            = 0U;
    s_ep1OutPid           = 0U;
    (void)memcpy(s_lineCoding, kDefaultLineCoding, sizeof(s_lineCoding));
}

static void
usbIrqHandler
(
    void
)
{
    const uint32_t status = usb_hw->ints;

    if ((status & USB_INTS_BUS_RESET_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_BUS_RESET_BITS);
        handleBusReset();
    }

    if ((status & USB_INTS_DEV_SUSPEND_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_SUSPENDED_BITS);
        s_bSuspended = true;
    }

    if ((status & USB_INTS_DEV_RESUME_FROM_HOST_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_RESUME_BITS);
        s_bSuspended = false;
    }

    if ((status & USB_INTS_SETUP_REQ_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_SETUP_REC_BITS);
        s_ep0InPid  = 1U;
        s_ep0OutPid = 1U;
        for (uint32_t i = 0U; i < 8U; ++i)
        {
            s_setup[i] = usb_dpram->setup_packet[i];
        }
        handleSetup();
    }

    if ((status & USB_INTS_BUFF_STATUS_BITS) != 0U)
    {
        const uint32_t buffers = usb_hw->buf_status;
        if ((buffers & (1UL << 0U)) != 0U)
        {
            hw_clear_bits(&usb_hw->buf_status, 1UL << 0U);
            handleEp0In();
        }
        if ((buffers & (1UL << 1U)) != 0U)
        {
            hw_clear_bits(&usb_hw->buf_status, 1UL << 1U);
            const uint16_t cnt = (uint16_t)(usb_dpram->ep_buf_ctrl[0].out &
                                            USB_BUF_CTRL_LEN_MASK);
            handleEp0Out(cnt);
        }
        if ((buffers & (1UL << 2U)) != 0U)
        {
            hw_clear_bits(&usb_hw->buf_status, 1UL << 2U);
            s_bTxBusy = false;
        }
        if ((buffers & (1UL << 3U)) != 0U)
        {
            hw_clear_bits(&usb_hw->buf_status, 1UL << 3U);
            const uint16_t cnt =
                (uint16_t)(usb_dpram->ep_buf_ctrl[CDC_EP_DATA].out &
                           USB_BUF_CTRL_LEN_MASK);
            handleEp1Out(cnt);
        }
        if ((buffers & (1UL << 4U)) != 0U)
        {
            hw_clear_bits(&usb_hw->buf_status, 1UL << 4U);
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
    s_bAddrPend   = false;
    s_pendingAddr = 0U;
    s_baud        = 115200UL;
    (void)memcpy(s_lineCoding, kDefaultLineCoding, sizeof(s_lineCoding));
    buildDeviceDesc();

    /* Warm UID cache before USB XIP/interrupts run. */
    uint8_t dummyUid[12];
    embrLiteChipUid(dummyUid);

    reset_block(RESETS_RESET_USBCTRL_BITS);
    unreset_block_wait(RESETS_RESET_USBCTRL_BITS);
    embrHalMmioZero32(usb_dpram, 4096U);

    usb_hw->muxing = USB_USB_MUXING_TO_PHY_BITS | USB_USB_MUXING_SOFTCON_BITS;
    usb_hw->pwr =
        USB_USB_PWR_VBUS_DETECT_BITS | USB_USB_PWR_VBUS_DETECT_OVERRIDE_EN_BITS;
    usb_hw->main_ctrl = USB_MAIN_CTRL_CONTROLLER_EN_BITS;
    usb_hw->sie_ctrl  = USB_SIE_CTRL_EP0_INT_1BUF_BITS;
    usb_hw->inte      = USB_INTE_BUFF_STATUS_BITS | USB_INTE_BUS_RESET_BITS |
                        USB_INTE_SETUP_REQ_BITS | USB_INTE_DEV_SUSPEND_BITS |
                        USB_INTE_DEV_RESUME_FROM_HOST_BITS;

    irq_set_exclusive_handler(USBCTRL_IRQ, usbIrqHandler);
    irq_set_enabled(USBCTRL_IRQ, true);

    s_bStarted = true;
    hw_set_bits(&usb_hw->sie_ctrl, USB_SIE_CTRL_PULLUP_EN_BITS);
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
        const uint32_t saved = save_and_disable_interrupts();
        if (s_bRxPaused && (rxRingFree() >= CDC_BULK_SIZE))
        {
            s_bRxPaused = false;
            armEp1Out();
        }
        restore_interrupts(saved);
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
        const uint32_t saved = save_and_disable_interrupts();
        if (!s_bConfigured || s_bSuspended)
        {
            restore_interrupts(saved);
            return false;
        }
        s_bTxBusy = true;
        volatile uint8_t *pDst =
            (volatile uint8_t *)usb_dpram + DPRAM_EP1_IN_OFF;
        for (uint16_t i = 0U; i < chunk; ++i)
        {
            pDst[i] = pData[off + i];
        }
        const uint32_t pid  = (s_ep1InPid != 0U) ? USB_BUF_CTRL_DATA1_PID
                                                 : USB_BUF_CTRL_DATA0_PID;
        s_ep1InPid         ^= 1U;
        writeBufCtrl(
            &usb_dpram->ep_buf_ctrl[CDC_EP_DATA].in,
            (uint32_t)chunk | USB_BUF_CTRL_FULL | pid | USB_BUF_CTRL_AVAIL
        );
        restore_interrupts(saved);

        const uint32_t start = embrLiteClockNowMs();
        while (s_bTxBusy)
        {
            if (!s_bConfigured || s_bSuspended ||
                ((uint32_t)(embrLiteClockNowMs() - start) >= CDC_WRITE_TMO_MS))
            {
                const uint32_t savedTmo = save_and_disable_interrupts();
                s_bTxBusy               = false;
                restore_interrupts(savedTmo);
                return false;
            }
        }
        off += chunk;
    }
    return true;
}

bool
embrLiteUsbTakeTouch
(
    void
)
{
    const uint32_t saved  = save_and_disable_interrupts();
    const bool     bTouch = s_bTouch;
    s_bTouch              = false;
    restore_interrupts(saved);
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
    irq_set_enabled(USBCTRL_IRQ, false);
    hw_clear_bits(&usb_hw->sie_ctrl, USB_SIE_CTRL_PULLUP_EN_BITS);
    usb_hw->main_ctrl = 0U;
    reset_block(RESETS_RESET_USBCTRL_BITS);
    s_bConfigured = false;
    s_bStarted    = false;
}
