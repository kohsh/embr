/**
 * @file usb_pcd.c
 * @brief RP2350 USB Full-Speed Device Controller (`usbctrl_hw` + 4 KB
 *        `usbctrl_dpram`) PCD HAL implementation (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/sleep_hold.h"
#include <embr/hal/mmio.h>
#include <embr/hal/usb_pcd.h>

/* ==== System Includes ===================================================== */
#include <hardware/flash.h>
#include <hardware/irq.h>
#include <hardware/regs/usb.h>
#include <hardware/resets.h>
#include <hardware/structs/usb.h>
#include <hardware/sync.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

#define RP2350_USB_NUM_EPS     16U
#define RP2350_USB_EPX_BASE    0x0180U
#define RP2350_USB_EPX_STRIDE  128U
#define RP2350_USB_IN_OFFSET   64U
#define RP2350_USB_DPRAM_SIZE  4096U
#define RP2350_USB_EP0_MAX_PKT 64U

/* ==== Internal Types ====================================================== */

typedef struct rp2350UsbPcd
{
    embrHalUsbPcdConfig_t cfg;
    bool                  bHoldsClocks; /**< The host expects it to answer. */
    uint8_t              *pOutBuf[RP2350_USB_NUM_EPS];
    uint32_t              outMaxLen[RP2350_USB_NUM_EPS];
    volatile uint32_t     lastRxCount[RP2350_USB_NUM_EPS];
    const uint8_t        *pInBuf[RP2350_USB_NUM_EPS];
    uint32_t              inRemain[RP2350_USB_NUM_EPS];
    uint32_t              inSent[RP2350_USB_NUM_EPS];
    uint16_t              inMaxPkt[RP2350_USB_NUM_EPS];
    uint16_t              outMaxPkt[RP2350_USB_NUM_EPS];
    uint8_t               inPid[RP2350_USB_NUM_EPS];
    uint8_t               outPid[RP2350_USB_NUM_EPS];
    uint8_t               pendingAddr;
    bool                  bAddrPending;
    volatile bool         bStarted;
    uint8_t               uid[8];
    bool                  bUidCached;
} rp2350UsbPcd_t;

_Static_assert(
    sizeof(rp2350UsbPcd_t) <= EMBR_HAL_USB_PCD_STORAGE_SIZE,
    "EMBR_HAL_USB_PCD_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350UsbPcd_t) <= 8U,
    "rp2350UsbPcd_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalUsbPcdObj_t, storage) % 8U) == 0U,
    "embrHalUsbPcdObj_t.storage must be 8-byte aligned"
);

/* ==== Private Variables =================================================== */

static embrHalUsbPcdObj_t *s_pUsbOwner = NULL;

/* ==== Forward Declarations ================================================ */

static bool              s_isSupportedUsbId(embrHalUsbId_t id);
static void              s_usbIrq(void);
static volatile uint8_t *s_dpramPtr(uint8_t epNum, bool bIn);
static uint32_t          s_dpramOffset(uint8_t epNum, bool bIn);
static void              s_writeBufCtrl(volatile uint32_t *pReg, uint32_t val);
static bool              s_usbIsHwPresent(void *pCtx);
static bool              s_usbStart(void *pCtx);
static void              s_usbSetAddress(void *pCtx, uint8_t address);
static void              s_usbEpOpen(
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

/* ==== Static Constants ==================================================== */

static const embrHalUsbPcdOps_t rp2350UsbPcdOps = {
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

    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->cfg = *pCfg;

    pObj->iface.pOps = &rp2350UsbPcdOps;
    pObj->iface.pCtx = pHw;
    s_pUsbOwner      = pObj;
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
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pObj->iface.pCtx;
    if (!pHw->bStarted)
    {
        return;
    }

    const uint32_t status = usb_hw->ints;

    if ((status & USB_INTS_BUS_RESET_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_BUS_RESET_BITS);
        usb_hw->dev_addr_ctrl = 0U;
        pHw->bAddrPending     = false;
        pHw->pendingAddr      = 0U;
        memset(pHw->inPid, 0, sizeof(pHw->inPid));
        memset(pHw->outPid, 0, sizeof(pHw->outPid));
        memset((void *)pHw->pInBuf, 0, sizeof(pHw->pInBuf));
        memset(pHw->inRemain, 0, sizeof(pHw->inRemain));
        memset(pHw->inSent, 0, sizeof(pHw->inSent));
        if (pHw->cfg.pCallbacks != NULL && pHw->cfg.pCallbacks->onReset != NULL)
        {
            pHw->cfg.pCallbacks->onReset(pHw->cfg.pCbCtx);
        }
    }

    if ((status & USB_INTS_DEV_SUSPEND_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_SUSPENDED_BITS);
        if (pHw->cfg.pCallbacks != NULL &&
            pHw->cfg.pCallbacks->onSuspend != NULL)
        {
            pHw->cfg.pCallbacks->onSuspend(pHw->cfg.pCbCtx);
        }
    }

    if ((status & USB_INTS_DEV_RESUME_FROM_HOST_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_RESUME_BITS);
        if (pHw->cfg.pCallbacks != NULL &&
            pHw->cfg.pCallbacks->onResume != NULL)
        {
            pHw->cfg.pCallbacks->onResume(pHw->cfg.pCbCtx);
        }
    }

    if ((status & USB_INTS_SETUP_REQ_BITS) != 0U)
    {
        hw_clear_bits(&usb_hw->sie_status, USB_SIE_STATUS_SETUP_REC_BITS);
        pHw->inPid[0]  = 1U;
        pHw->outPid[0] = 1U;

        uint8_t                 setup[8];
        const volatile uint8_t *pSetup = usb_dpram->setup_packet;
        for (uint32_t i = 0U; i < 8U; ++i)
        {
            setup[i] = pSetup[i];
        }
        if (pHw->cfg.pCallbacks != NULL && pHw->cfg.pCallbacks->onSetup != NULL)
        {
            pHw->cfg.pCallbacks->onSetup(pHw->cfg.pCbCtx, setup);
        }
    }

    if ((status & USB_INTS_BUFF_STATUS_BITS) != 0U)
    {
        const uint32_t buffers = usb_hw->buf_status;
        for (uint8_t ep = 0U; ep < RP2350_USB_NUM_EPS; ++ep)
        {
            const uint32_t inBit = 1UL << ((uint32_t)ep * 2U);
            if ((buffers & inBit) != 0U)
            {
                hw_clear_bits(&usb_hw->buf_status, inBit);
                if (ep == 0U && pHw->bAddrPending)
                {
                    usb_hw->dev_addr_ctrl = pHw->pendingAddr;
                    pHw->bAddrPending     = false;
                }
                if (pHw->inRemain[ep] > 0U && pHw->pInBuf[ep] != NULL)
                {
                    const uint32_t    maxPkt = (pHw->inMaxPkt[ep] != 0U)
                                                   ? pHw->inMaxPkt[ep]
                                                   : RP2350_USB_EP0_MAX_PKT;
                    const uint32_t    chunk  = (pHw->inRemain[ep] > maxPkt)
                                                   ? maxPkt
                                                   : pHw->inRemain[ep];
                    volatile uint8_t *pDst   = s_dpramPtr(ep, true);
                    for (uint32_t i = 0U; i < chunk; ++i)
                    {
                        pDst[i] = pHw->pInBuf[ep][i];
                    }
                    pHw->pInBuf[ep]   += chunk;
                    pHw->inRemain[ep] -= chunk;
                    pHw->inSent[ep]   += chunk;

                    const uint32_t pid  = (pHw->inPid[ep] != 0U)
                                              ? USB_BUF_CTRL_DATA1_PID
                                              : USB_BUF_CTRL_DATA0_PID;
                    pHw->inPid[ep]     ^= 1U;
                    s_writeBufCtrl(
                        &usb_dpram->ep_buf_ctrl[ep].in,
                        (chunk & USB_BUF_CTRL_LEN_MASK) | USB_BUF_CTRL_FULL |
                            pid | USB_BUF_CTRL_AVAIL
                    );
                }
                else
                {
                    pHw->pInBuf[ep]   = NULL;
                    pHw->inRemain[ep] = 0U;
                    if (pHw->cfg.pCallbacks != NULL &&
                        pHw->cfg.pCallbacks->onDataIn != NULL)
                    {
                        pHw->cfg.pCallbacks->onDataIn(pHw->cfg.pCbCtx, ep);
                    }
                }
            }

            const uint32_t outBit = 1UL << (((uint32_t)ep * 2U) + 1U);
            if ((buffers & outBit) != 0U)
            {
                hw_clear_bits(&usb_hw->buf_status, outBit);
                const uint32_t rxLen =
                    usb_dpram->ep_buf_ctrl[ep].out & USB_BUF_CTRL_LEN_MASK;
                uint32_t copyLen = rxLen;
                if (copyLen > pHw->outMaxLen[ep])
                {
                    copyLen = pHw->outMaxLen[ep];
                }
                if (pHw->pOutBuf[ep] != NULL && copyLen > 0U)
                {
                    const volatile uint8_t *pSrc = s_dpramPtr(ep, false);
                    for (uint32_t i = 0U; i < copyLen; ++i)
                    {
                        pHw->pOutBuf[ep][i] = pSrc[i];
                    }
                }
                pHw->lastRxCount[ep] = rxLen;
                if (pHw->cfg.pCallbacks != NULL &&
                    pHw->cfg.pCallbacks->onDataOut != NULL)
                {
                    pHw->cfg.pCallbacks->onDataOut(pHw->cfg.pCbCtx, ep);
                }
            }
        }
    }
}

/* ==== Static Function Implementations ===================================== */

static bool
s_isSupportedUsbId
(
    embrHalUsbId_t id
)
{
    return (id == EMBR_HAL_USB_RP2350) || (id == EMBR_HAL_USB_OTG_FS);
}

static void
s_usbIrq
(
    void
)
{
    embrHalUsbPcdIrqHandler(s_pUsbOwner);
}

static uint32_t
s_dpramOffset
(
    uint8_t epNum,
    bool    bIn
)
{
    if (epNum == 0U)
    {
        return (uint32_t)offsetof(usb_device_dpram_t, ep0_buf_a);
    }
    return RP2350_USB_EPX_BASE +
           (((uint32_t)epNum - 1U) * RP2350_USB_EPX_STRIDE) +
           (bIn ? RP2350_USB_IN_OFFSET : 0U);
}

static volatile uint8_t *
s_dpramPtr
(
    uint8_t epNum,
    bool    bIn
)
{
    return (volatile uint8_t *)usb_dpram + s_dpramOffset(epNum, bIn);
}

static void
s_writeBufCtrl
(
    volatile uint32_t *pReg,
    uint32_t           val
)
{
    *pReg = val & ~USB_BUF_CTRL_AVAIL;
    __dmb();
    *pReg = val;
}

static bool
s_usbIsHwPresent
(
    void *pCtx
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL || !s_isSupportedUsbId(pHw->cfg.usb))
    {
        return false;
    }
    unreset_block_wait(RESETS_RESET_USBCTRL_BITS);

    volatile uint8_t *const pProbe = &usb_dpram->ep0_buf_a[0];
    const uint8_t           saved  = *pProbe;
    *pProbe                        = 0xA5U;
    __dsb();
    const bool bFirstOk = (*pProbe == 0xA5U);
    *pProbe             = 0x5AU;
    __dsb();
    const bool bSecondOk = (*pProbe == 0x5AU);
    *pProbe              = saved;
    __dsb();
    return bFirstOk && bSecondOk;
}

static bool
s_usbStart
(
    void *pCtx
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL || !s_isSupportedUsbId(pHw->cfg.usb))
    {
        return false;
    }

    if (!pHw->bUidCached)
    {
        flash_get_unique_id(pHw->uid);
        pHw->bUidCached = true;
    }

    reset_block(RESETS_RESET_USBCTRL_BITS);
    unreset_block_wait(RESETS_RESET_USBCTRL_BITS);
    embrHalMmioZero32(usb_dpram, RP2350_USB_DPRAM_SIZE);

    usb_hw->muxing = USB_USB_MUXING_TO_PHY_BITS | USB_USB_MUXING_SOFTCON_BITS;
    usb_hw->pwr =
        USB_USB_PWR_VBUS_DETECT_BITS | USB_USB_PWR_VBUS_DETECT_OVERRIDE_EN_BITS;
    usb_hw->main_ctrl = USB_MAIN_CTRL_CONTROLLER_EN_BITS;
    usb_hw->sie_ctrl  = USB_SIE_CTRL_EP0_INT_1BUF_BITS;
    usb_hw->inte      = USB_INTE_BUFF_STATUS_BITS | USB_INTE_BUS_RESET_BITS |
                        USB_INTE_SETUP_REQ_BITS | USB_INTE_DEV_SUSPEND_BITS |
                        USB_INTE_DEV_RESUME_FROM_HOST_BITS;

    irq_set_exclusive_handler(USBCTRL_IRQ, s_usbIrq);
    irq_set_enabled(USBCTRL_IRQ, true);

    pHw->bStarted = true;
    hw_set_bits(&usb_hw->sie_ctrl, USB_SIE_CTRL_PULLUP_EN_BITS);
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
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw != NULL)
    {
        pHw->pendingAddr  = address & 0x7FU;
        pHw->bAddrPending = true;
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
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    const bool    bIn   = (epAddr & 0x80U) != 0U;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return;
    }
    const uint16_t capped = (maxPkt == 0U || maxPkt > RP2350_USB_EP0_MAX_PKT)
                                ? RP2350_USB_EP0_MAX_PKT
                                : maxPkt;

    if (epNum == 0U)
    {
        if (bIn)
        {
            pHw->inMaxPkt[0] = capped;
            pHw->inPid[0]    = 1U;
            pHw->pInBuf[0]   = NULL;
            pHw->inRemain[0] = 0U;
            pHw->inSent[0]   = 0U;
        }
        else
        {
            pHw->outMaxPkt[0] = capped;
            pHw->outPid[0]    = 1U;
        }
        return;
    }

    const uint32_t offset = s_dpramOffset(epNum, bIn);
    const uint32_t ctrl =
        EP_CTRL_ENABLE_BITS | EP_CTRL_INTERRUPT_PER_BUFFER |
        (((uint32_t)epType & 0x3U) << EP_CTRL_BUFFER_TYPE_LSB) | offset;

    if (bIn)
    {
        pHw->inMaxPkt[epNum]              = capped;
        pHw->inPid[epNum]                 = 0U;
        pHw->pInBuf[epNum]                = NULL;
        pHw->inRemain[epNum]              = 0U;
        pHw->inSent[epNum]                = 0U;
        usb_dpram->ep_buf_ctrl[epNum].in  = 0U;
        usb_dpram->ep_ctrl[epNum - 1U].in = ctrl;
    }
    else
    {
        pHw->outMaxPkt[epNum]              = capped;
        pHw->outPid[epNum]                 = 0U;
        usb_dpram->ep_buf_ctrl[epNum].out  = 0U;
        usb_dpram->ep_ctrl[epNum - 1U].out = ctrl;
    }
}

static void
s_usbEpClose
(
    void   *pCtx,
    uint8_t epAddr
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    const bool    bIn   = (epAddr & 0x80U) != 0U;
    if (epNum == 0U || epNum >= RP2350_USB_NUM_EPS)
    {
        return;
    }
    if (bIn)
    {
        pHw->pInBuf[epNum]                = NULL;
        pHw->inRemain[epNum]              = 0U;
        pHw->inSent[epNum]                = 0U;
        pHw->inMaxPkt[epNum]              = 0U;
        usb_dpram->ep_ctrl[epNum - 1U].in = 0U;
        usb_dpram->ep_buf_ctrl[epNum].in  = 0U;
    }
    else
    {
        pHw->outMaxPkt[epNum]              = 0U;
        usb_dpram->ep_ctrl[epNum - 1U].out = 0U;
        usb_dpram->ep_buf_ctrl[epNum].out  = 0U;
    }
}

static void
s_usbEpFlush
(
    void   *pCtx,
    uint8_t epAddr
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    const bool    bIn   = (epAddr & 0x80U) != 0U;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return;
    }
    if (bIn)
    {
        pHw->pInBuf[epNum]               = NULL;
        pHw->inRemain[epNum]             = 0U;
        pHw->inSent[epNum]               = 0U;
        usb_dpram->ep_buf_ctrl[epNum].in = 0U;
    }
    else
    {
        usb_dpram->ep_buf_ctrl[epNum].out = 0U;
    }
}

static void
s_usbEpSetStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    (void)pCtx;
    const uint8_t epNum = epAddr & 0x0FU;
    const bool    bIn   = (epAddr & 0x80U) != 0U;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return;
    }
    const uint32_t saved = save_and_disable_interrupts();
    if (epNum == 0U)
    {
        hw_set_bits(
            &usb_hw->ep_stall_arm,
            bIn ? USB_EP_STALL_ARM_EP0_IN_BITS : USB_EP_STALL_ARM_EP0_OUT_BITS
        );
    }
    if (bIn)
    {
        usb_dpram->ep_buf_ctrl[epNum].in |= USB_BUF_CTRL_STALL;
    }
    else
    {
        usb_dpram->ep_buf_ctrl[epNum].out |= USB_BUF_CTRL_STALL;
    }
    restore_interrupts(saved);
}

static void
s_usbEpClrStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    const bool    bIn   = (epAddr & 0x80U) != 0U;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return;
    }
    const uint32_t saved = save_and_disable_interrupts();
    if (bIn)
    {
        pHw->inPid[epNum]                 = 0U;
        usb_dpram->ep_buf_ctrl[epNum].in &= ~USB_BUF_CTRL_STALL;
    }
    else
    {
        pHw->outPid[epNum]                 = 0U;
        usb_dpram->ep_buf_ctrl[epNum].out &= ~USB_BUF_CTRL_STALL;
    }
    restore_interrupts(saved);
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
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    if (pBuf == NULL && len > 0U)
    {
        return false;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return false;
    }
    const uint32_t saved  = save_and_disable_interrupts();
    const uint32_t maxPkt = (pHw->inMaxPkt[epNum] != 0U)
                                ? pHw->inMaxPkt[epNum]
                                : RP2350_USB_EP0_MAX_PKT;
    const uint32_t chunk  = (len > maxPkt) ? maxPkt : len;

    pHw->pInBuf[epNum] = (pBuf != NULL && len > chunk) ? (pBuf + chunk) : NULL;
    pHw->inRemain[epNum] = len - chunk;
    pHw->inSent[epNum]   = chunk;

    if (chunk > 0U && pBuf != NULL)
    {
        volatile uint8_t *pDst = s_dpramPtr(epNum, true);
        for (uint32_t i = 0U; i < chunk; ++i)
        {
            pDst[i] = pBuf[i];
        }
    }

    const uint32_t pid  = (pHw->inPid[epNum] != 0U) ? USB_BUF_CTRL_DATA1_PID
                                                    : USB_BUF_CTRL_DATA0_PID;
    pHw->inPid[epNum]  ^= 1U;
    s_writeBufCtrl(
        &usb_dpram->ep_buf_ctrl[epNum].in, (chunk & USB_BUF_CTRL_LEN_MASK) |
                                               USB_BUF_CTRL_FULL | pid |
                                               USB_BUF_CTRL_AVAIL
    );
    restore_interrupts(saved);
    return true;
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
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return false;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return false;
    }
    const uint32_t saved  = save_and_disable_interrupts();
    const uint32_t maxPkt = (pHw->outMaxPkt[epNum] != 0U)
                                ? pHw->outMaxPkt[epNum]
                                : RP2350_USB_EP0_MAX_PKT;
    const uint32_t rxLen  = (len > maxPkt) ? maxPkt : len;

    pHw->pOutBuf[epNum]   = pBuf;
    pHw->outMaxLen[epNum] = rxLen;

    const uint32_t pid  = (pHw->outPid[epNum] != 0U) ? USB_BUF_CTRL_DATA1_PID
                                                     : USB_BUF_CTRL_DATA0_PID;
    pHw->outPid[epNum] ^= 1U;
    s_writeBufCtrl(
        &usb_dpram->ep_buf_ctrl[epNum].out,
        (rxLen & USB_BUF_CTRL_LEN_MASK) | pid | USB_BUF_CTRL_AVAIL
    );
    restore_interrupts(saved);
    return true;
}

static uint32_t
s_usbEpGetRxCount
(
    void   *pCtx,
    uint8_t epAddr
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (pHw == NULL)
    {
        return 0U;
    }
    const uint8_t epNum = epAddr & 0x0FU;
    if (epNum >= RP2350_USB_NUM_EPS)
    {
        return 0U;
    }
    return pHw->lastRxCount[epNum];
}

static void
s_usbGetDeviceUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    rp2350UsbPcd_t *pHw = (rp2350UsbPcd_t *)pCtx;
    if (uidOut == NULL)
    {
        return;
    }
    uint8_t id[8] = {0};
    if (pHw != NULL && pHw->bUidCached)
    {
        memcpy(id, pHw->uid, sizeof(id));
    }
    else
    {
        flash_get_unique_id(id);
    }
    uidOut[0] = (uint32_t)id[0] | ((uint32_t)id[1] << 8U) |
                ((uint32_t)id[2] << 16U) | ((uint32_t)id[3] << 24U);
    uidOut[1] = (uint32_t)id[4] | ((uint32_t)id[5] << 8U) |
                ((uint32_t)id[6] << 16U) | ((uint32_t)id[7] << 24U);
    uidOut[2] = uidOut[0] ^ uidOut[1];
}
