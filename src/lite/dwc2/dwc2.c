/**
 * @file dwc2.c
 * @ingroup embr_lite_dwc2
 * @brief `embrHalUsbPcdOps_t` adapter over the Synopsys DWC2 register block.
 */

/* ==== Application Includes ================================================ */
#include "dwc2_internal.h"

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct dwc2PcdState
{
    embrLiteDwc2Config_t   dwcCfg;
    embrHalUsbPcdConfig_t  pcdCfg;
    embrLiteDwc2Platform_t platform;
    volatile bool          bStarted;
    uint8_t                setup[8];
    uint8_t               *pOutBuf[EMBR_LITE_DWC2_MAX_EPS];
    uint32_t               outMaxLen[EMBR_LITE_DWC2_MAX_EPS];
    volatile uint32_t      outRxCount[EMBR_LITE_DWC2_MAX_EPS];
    const uint8_t         *pInBuf[EMBR_LITE_DWC2_MAX_EPS];
    volatile uint32_t      inTotal[EMBR_LITE_DWC2_MAX_EPS];
    volatile uint32_t      inSent[EMBR_LITE_DWC2_MAX_EPS];
    uint16_t               inMaxPkt[EMBR_LITE_DWC2_MAX_EPS];
    uint16_t               outMaxPkt[EMBR_LITE_DWC2_MAX_EPS];
} dwc2PcdState_t;

_Static_assert(
    sizeof(dwc2PcdState_t) <= EMBR_HAL_USB_PCD_STORAGE_SIZE,
    "EMBR_HAL_USB_PCD_STORAGE_SIZE is too small for dwc2PcdState_t"
);
_Static_assert(
    _Alignof(dwc2PcdState_t) <= 8U,
    "dwc2PcdState_t alignment exceeds storage alignment"
);

/* ==== Forward Declarations ================================================ */

static bool s_pcdIsHwPresent(void *pCtx);
static bool s_pcdStart(void *pCtx);
static void s_pcdSetAddress(void *pCtx, uint8_t address);
static void s_pcdEpOpen(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    embrHalUsbEpType_t epType
);
static void s_pcdEpClose(void *pCtx, uint8_t epAddr);
static void s_pcdEpFlush(void *pCtx, uint8_t epAddr);
static void s_pcdEpSetStall(void *pCtx, uint8_t epAddr);
static void s_pcdEpClrStall(void *pCtx, uint8_t epAddr);
static bool
s_pcdEpTransmit(void *pCtx, uint8_t epAddr, const uint8_t *pBuf, uint32_t len);
static bool
s_pcdEpReceive(void *pCtx, uint8_t epAddr, uint8_t *pBuf, uint32_t len);
static uint32_t s_pcdEpGetRxCount(void *pCtx, uint8_t epAddr);
static void     s_pcdGetDeviceUid(void *pCtx, uint32_t uidOut[3]);

/* ==== Static Constants ==================================================== */

static const embrHalUsbPcdOps_t kDwc2PcdOps = {
    .isHwPresent  = s_pcdIsHwPresent,
    .start        = s_pcdStart,
    .setAddress   = s_pcdSetAddress,
    .epOpen       = s_pcdEpOpen,
    .epClose      = s_pcdEpClose,
    .epFlush      = s_pcdEpFlush,
    .epSetStall   = s_pcdEpSetStall,
    .epClrStall   = s_pcdEpClrStall,
    .epTransmit   = s_pcdEpTransmit,
    .epReceive    = s_pcdEpReceive,
    .epGetRxCount = s_pcdEpGetRxCount,
    .getDeviceUid = s_pcdGetDeviceUid,
};

/* ==== Private Helpers ===================================================== */

static uint8_t
s_epCount
(
    const dwc2PcdState_t *pHw
)
{
    uint8_t n = pHw->dwcCfg.epCount;
    if (n == 0U || n > EMBR_LITE_DWC2_MAX_EPS)
    {
        return 4U;
    }
    return n;
}

static void
s_sendNextInPacket
(
    dwc2PcdState_t *pHw,
    uint8_t         epNum
)
{
    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const uint32_t remain = pHw->inTotal[epNum] - pHw->inSent[epNum];
    const uint16_t maxPkt =
        (pHw->inMaxPkt[epNum] > 0U) ? pHw->inMaxPkt[epNum] : 64U;
    const uint32_t pktLen = (remain > maxPkt) ? maxPkt : remain;

    s_dwc2RegWrite(
        base, pPlat, DWC2_DIEPTSIZ(epNum), (1UL << 19U) | (pktLen & 0x7FFFFUL)
    );
    uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(epNum));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DIEPCTL(epNum),
        ctl | DWC2_DEPCTL_CNAK | DWC2_DEPCTL_EPENA
    );

    const uint8_t *pSrc = pHw->pInBuf[epNum] + pHw->inSent[epNum];
    for (uint32_t i = 0U; i < pktLen; i += 4U)
    {
        uint32_t word = 0U;
        for (uint32_t b = 0U; (b < 4U) && ((i + b) < pktLen); ++b)
        {
            word |= (uint32_t)pSrc[i + b] << (8U * b);
        }
        s_dwc2RegWrite(base, pPlat, DWC2_FIFO(epNum), word);
    }
    pHw->inSent[epNum] += pktLen;
}

static void
s_readFifo
(
    const dwc2PcdState_t *pHw,
    uint8_t              *pDst,
    uint32_t              dstCap,
    uint32_t              count
)
{
    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;

    for (uint32_t i = 0U; i < count; i += 4U)
    {
        const uint32_t word = s_dwc2RegRead(base, pPlat, DWC2_FIFO(0U));
        for (uint32_t b = 0U; (b < 4U) && ((i + b) < count); ++b)
        {
            if (pDst != NULL && (i + b) < dstCap)
            {
                pDst[i + b] = (uint8_t)(word >> (8U * b));
            }
        }
    }
}

static void
s_onRxLevel
(
    dwc2PcdState_t *pHw
)
{
    const uint32_t status =
        s_dwc2RegRead(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_GRXSTSP);
    const uint8_t  ep    = (uint8_t)(status & 0xFU);
    const uint32_t count = (status >> 4U) & 0x7FFU;
    const uint32_t pkt   = (status >> 17U) & 0xFU;

    if (pkt == DWC2_PKT_SETUP_DATA)
    {
        s_readFifo(pHw, pHw->setup, sizeof(pHw->setup), count);
    }
    else if ((pkt == DWC2_PKT_OUT_DATA) && (ep < EMBR_LITE_DWC2_MAX_EPS))
    {
        s_readFifo(pHw, pHw->pOutBuf[ep], pHw->outMaxLen[ep], count);
        embrHalAtomicStoreU32Rel(&pHw->outRxCount[ep], count);
    }
    else
    {
        s_readFifo(pHw, NULL, 0U, count);
    }
}

static void
s_onReset
(
    dwc2PcdState_t *pHw
)
{
    const uintptr_t               base    = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat   = &pHw->platform;
    const uint8_t                 epCount = s_epCount(pHw);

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
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPTSIZ(0U), (3UL << 29U) | (1UL << 19U) | 24U
    );

    if (pHw->pcdCfg.pCallbacks != NULL &&
        pHw->pcdCfg.pCallbacks->onReset != NULL)
    {
        pHw->pcdCfg.pCallbacks->onReset(pHw->pcdCfg.pCbCtx);
    }
}

/* ==== Operations Table ==================================================== */

static bool
s_pcdIsHwPresent
(
    void *pCtx
)
{
    const dwc2PcdState_t *pHw = (const dwc2PcdState_t *)pCtx;
    if (pHw == NULL || pHw->dwcCfg.baseAddr == 0U)
    {
        return false;
    }
    const uint32_t cid =
        s_dwc2RegRead(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_CID);
    return (cid != 0U) &&
           ((cid & 0xFFFF0000U) == 0U || (cid & 0xFFFF0000U) == 0x4F540000U);
}

static bool
s_pcdStart
(
    void *pCtx
)
{
    dwc2PcdState_t *pHw = (dwc2PcdState_t *)pCtx;
    if (pHw == NULL || pHw->dwcCfg.baseAddr == 0U)
    {
        return false;
    }
    if (!s_dwc2CoreInit(&pHw->dwcCfg, &pHw->platform))
    {
        return false;
    }
    embrHalAtomicStoreBoolRel(&pHw->bStarted, true);
    if (pHw->platform.irqEnable != NULL)
    {
        pHw->platform.irqEnable(pHw->platform.pCtx, true);
    }
    uint32_t gahb =
        s_dwc2RegRead(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_GAHBCFG);
    s_dwc2RegWrite(
        pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_GAHBCFG,
        gahb | DWC2_GAHBCFG_GINT
    );
    uint32_t dctl =
        s_dwc2RegRead(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_DCTL);
    s_dwc2RegWrite(
        pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_DCTL, dctl & ~DWC2_DCTL_SDIS
    );
    return true;
}

static void
s_pcdSetAddress
(
    void   *pCtx,
    uint8_t address
)
{
    const dwc2PcdState_t *pHw = (const dwc2PcdState_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    uint32_t dcfg =
        s_dwc2RegRead(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_DCFG);
    dcfg = (dcfg & ~DWC2_DCFG_DAD_MSK) |
           (((uint32_t)address & 0x7FUL) << DWC2_DCFG_DAD_POS);
    s_dwc2RegWrite(pHw->dwcCfg.baseAddr, &pHw->platform, DWC2_DCFG, dcfg);
}

static void
s_pcdEpOpen
(
    void              *pCtx,
    uint8_t            epAddr,
    uint16_t           maxPkt,
    embrHalUsbEpType_t epType
)
{
    dwc2PcdState_t *pHw   = (dwc2PcdState_t *)pCtx;
    const uint8_t   epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return;
    }

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const bool                    bIsIn = (epAddr & 0x80U) != 0U;
    const uint32_t mpsVal = (epNum == 0U) ? 0U : (maxPkt & 0x7FFU);
    uint32_t       ctl = DWC2_DEPCTL_USBAEP | DWC2_DEPCTL_SD0PID_SEVNFRM |
                         (((uint32_t)epType & 0x3UL) << DWC2_DEPCTL_EPTYP_POS) |
                         mpsVal;

    uint32_t daintmsk = s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);
    if (bIsIn)
    {
        pHw->inMaxPkt[epNum]  = maxPkt;
        ctl                  |= ((uint32_t)epNum << DWC2_DEPCTL_TXFNUM_POS);
        s_dwc2RegWrite(base, pPlat, DWC2_DIEPCTL(epNum), ctl);
        daintmsk |= (1UL << epNum);
    }
    else
    {
        pHw->outMaxPkt[epNum] = maxPkt;
        s_dwc2RegWrite(base, pPlat, DWC2_DOEPCTL(epNum), ctl);
        daintmsk |= (1UL << (16U + epNum));
    }
    s_dwc2RegWrite(base, pPlat, DWC2_DAINTMSK, daintmsk);
}

static void
s_pcdEpClose
(
    void   *pCtx,
    uint8_t epAddr
)
{
    const dwc2PcdState_t *pHw   = (const dwc2PcdState_t *)pCtx;
    const uint8_t         epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return;
    }

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const bool                    bIsIn = (epAddr & 0x80U) != 0U;

    uint32_t daintmsk = s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);
    if (bIsIn)
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPCTL(epNum), ctl & ~DWC2_DEPCTL_USBAEP
        );
        daintmsk &= ~(1UL << epNum);
    }
    else
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DOEPCTL(epNum), ctl & ~DWC2_DEPCTL_USBAEP
        );
        daintmsk &= ~(1UL << (16U + epNum));
    }
    s_dwc2RegWrite(base, pPlat, DWC2_DAINTMSK, daintmsk);
}

static void
s_pcdEpFlush
(
    void   *pCtx,
    uint8_t epAddr
)
{
    const dwc2PcdState_t *pHw = (const dwc2PcdState_t *)pCtx;
    if (pHw == NULL)
    {
        return;
    }
    if ((epAddr & 0x80U) != 0U)
    {
        s_dwc2FlushTx(pHw->dwcCfg.baseAddr, &pHw->platform, epAddr & 0x0FU);
    }
    else
    {
        s_dwc2FlushRx(pHw->dwcCfg.baseAddr, &pHw->platform);
    }
}

static void
s_pcdEpSetStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    const dwc2PcdState_t *pHw   = (const dwc2PcdState_t *)pCtx;
    const uint8_t         epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return;
    }

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    if ((epAddr & 0x80U) != 0U || epNum == 0U)
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPCTL(epNum), ctl | DWC2_DEPCTL_STALL
        );
    }
    if ((epAddr & 0x80U) == 0U)
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DOEPCTL(epNum), ctl | DWC2_DEPCTL_STALL
        );
    }
}

static void
s_pcdEpClrStall
(
    void   *pCtx,
    uint8_t epAddr
)
{
    const dwc2PcdState_t *pHw   = (const dwc2PcdState_t *)pCtx;
    const uint8_t         epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return;
    }

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    if ((epAddr & 0x80U) != 0U)
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DIEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DIEPCTL(epNum),
            (ctl & ~DWC2_DEPCTL_STALL) | DWC2_DEPCTL_SD0PID_SEVNFRM
        );
    }
    else
    {
        uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(epNum));
        s_dwc2RegWrite(
            base, pPlat, DWC2_DOEPCTL(epNum),
            (ctl & ~DWC2_DEPCTL_STALL) | DWC2_DEPCTL_SD0PID_SEVNFRM
        );
    }
}

static bool
s_pcdEpTransmit
(
    void          *pCtx,
    uint8_t        epAddr,
    const uint8_t *pBuf,
    uint32_t       len
)
{
    dwc2PcdState_t *pHw   = (dwc2PcdState_t *)pCtx;
    const uint8_t   epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return false;
    }
    pHw->pInBuf[epNum] = pBuf;
    embrHalAtomicStoreU32Rel(&pHw->inTotal[epNum], len);
    embrHalAtomicStoreU32Rel(&pHw->inSent[epNum], 0U);
    s_sendNextInPacket(pHw, epNum);
    return true;
}

static bool
s_pcdEpReceive
(
    void    *pCtx,
    uint8_t  epAddr,
    uint8_t *pBuf,
    uint32_t len
)
{
    dwc2PcdState_t *pHw   = (dwc2PcdState_t *)pCtx;
    const uint8_t   epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return false;
    }
    pHw->pOutBuf[epNum]   = pBuf;
    pHw->outMaxLen[epNum] = len;
    embrHalAtomicStoreU32Rel(&pHw->outRxCount[epNum], 0U);

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const uint32_t                tsiz =
        (epNum == 0U) ? ((3UL << 29U) | (1UL << 19U) | (len > 0U ? len : 64U))
                      : ((1UL << 19U) | (len & 0x7FFFFUL));
    s_dwc2RegWrite(base, pPlat, DWC2_DOEPTSIZ(epNum), tsiz);
    uint32_t ctl = s_dwc2RegRead(base, pPlat, DWC2_DOEPCTL(epNum));
    s_dwc2RegWrite(
        base, pPlat, DWC2_DOEPCTL(epNum),
        ctl | DWC2_DEPCTL_CNAK | DWC2_DEPCTL_EPENA
    );
    return true;
}

static uint32_t
s_pcdEpGetRxCount
(
    void   *pCtx,
    uint8_t epAddr
)
{
    const dwc2PcdState_t *pHw   = (const dwc2PcdState_t *)pCtx;
    const uint8_t         epNum = epAddr & 0x0FU;
    if (pHw == NULL || epNum >= EMBR_LITE_DWC2_MAX_EPS)
    {
        return 0U;
    }
    return embrHalAtomicLoadU32Acq(&pHw->outRxCount[epNum]);
}

static void
s_pcdGetDeviceUid
(
    void    *pCtx,
    uint32_t uidOut[3]
)
{
    const dwc2PcdState_t *pHw = (const dwc2PcdState_t *)pCtx;
    if (uidOut == NULL)
    {
        return;
    }
    if (pHw != NULL && pHw->platform.getUid != NULL)
    {
        pHw->platform.getUid(pHw->platform.pCtx, uidOut);
        return;
    }
    uidOut[0] = 0U;
    uidOut[1] = 0U;
    uidOut[2] = 0U;
}

/* ==== Public Function Implementations ===================================== */

bool
embrLiteDwc2PcdInit
(
    embrHalUsbPcdObj_t           *pObj,
    const embrHalUsbPcdConfig_t  *pPcdCfg,
    const embrLiteDwc2Config_t   *pDwcCfg,
    const embrLiteDwc2Platform_t *pPlatform
)
{
    if (pObj == NULL || pPcdCfg == NULL || pDwcCfg == NULL ||
        pDwcCfg->baseAddr == 0U)
    {
        return false;
    }

    dwc2PcdState_t *pHw = (dwc2PcdState_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->dwcCfg = *pDwcCfg;
    pHw->pcdCfg = *pPcdCfg;
    if (pPlatform != NULL)
    {
        pHw->platform = *pPlatform;
    }

    pObj->iface.pOps = &kDwc2PcdOps;
    pObj->iface.pCtx = pHw;
    return true;
}

static void
s_pcdHandleOepInt
(
    dwc2PcdState_t *pHw
)
{
    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const uint32_t daint   = s_dwc2RegRead(base, pPlat, DWC2_DAINT) &
                             s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);
    const uint8_t  epCount = s_epCount(pHw);
    for (uint8_t ep = 0U; ep < epCount; ++ep)
    {
        if ((daint & (1UL << (16U + ep))) == 0U)
        {
            continue;
        }
        const uint32_t flags = s_dwc2RegRead(base, pPlat, DWC2_DOEPINT(ep));
        s_dwc2RegWrite(base, pPlat, DWC2_DOEPINT(ep), flags);
        if (((flags & DWC2_DOEPINT_XFRC) != 0U) &&
            (pHw->pcdCfg.pCallbacks != NULL) &&
            (pHw->pcdCfg.pCallbacks->onDataOut != NULL))
        {
            pHw->pcdCfg.pCallbacks->onDataOut(pHw->pcdCfg.pCbCtx, ep);
        }
        if ((ep == 0U) && ((flags & DWC2_DOEPINT_STUP) != 0U) &&
            (pHw->pcdCfg.pCallbacks != NULL) &&
            (pHw->pcdCfg.pCallbacks->onSetup != NULL))
        {
            pHw->pcdCfg.pCallbacks->onSetup(pHw->pcdCfg.pCbCtx, pHw->setup);
        }
    }
}

static void
s_pcdHandleIepInt
(
    dwc2PcdState_t *pHw
)
{
    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const uint32_t daint   = s_dwc2RegRead(base, pPlat, DWC2_DAINT) &
                             s_dwc2RegRead(base, pPlat, DWC2_DAINTMSK);
    const uint8_t  epCount = s_epCount(pHw);
    for (uint8_t ep = 0U; ep < epCount; ++ep)
    {
        if ((daint & (1UL << ep)) == 0U)
        {
            continue;
        }
        const uint32_t flags = s_dwc2RegRead(base, pPlat, DWC2_DIEPINT(ep));
        s_dwc2RegWrite(base, pPlat, DWC2_DIEPINT(ep), flags);
        if ((flags & DWC2_DIEPINT_XFRC) != 0U)
        {
            if (pHw->inSent[ep] < pHw->inTotal[ep])
            {
                s_sendNextInPacket(pHw, ep);
            }
            else if (pHw->pcdCfg.pCallbacks != NULL &&
                     pHw->pcdCfg.pCallbacks->onDataIn != NULL)
            {
                pHw->pcdCfg.pCallbacks->onDataIn(pHw->pcdCfg.pCbCtx, ep);
            }
        }
    }
}

void
embrLiteDwc2PcdIrqHandler
(
    embrHalUsbPcdObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    dwc2PcdState_t *pHw = (dwc2PcdState_t *)pObj->iface.pCtx;
    if (!embrHalAtomicLoadBoolAcq(&pHw->bStarted))
    {
        return;
    }

    const uintptr_t               base  = pHw->dwcCfg.baseAddr;
    const embrLiteDwc2Platform_t *pPlat = &pHw->platform;
    const uint32_t pending = s_dwc2RegRead(base, pPlat, DWC2_GINTSTS) &
                             s_dwc2RegRead(base, pPlat, DWC2_GINTMSK);

    if ((pending & DWC2_GINTSTS_USBRST) != 0U)
    {
        s_onReset(pHw);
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
        s_onRxLevel(pHw);
        s_dwc2RegWrite(base, pPlat, DWC2_GINTMSK, msk);
    }
    if ((pending & DWC2_GINTSTS_OEPINT) != 0U)
    {
        s_pcdHandleOepInt(pHw);
    }
    if ((pending & DWC2_GINTSTS_IEPINT) != 0U)
    {
        s_pcdHandleIepInt(pHw);
    }
    if ((pending & DWC2_GINTSTS_USBSUSP) != 0U)
    {
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_USBSUSP);
        if (pHw->pcdCfg.pCallbacks != NULL &&
            pHw->pcdCfg.pCallbacks->onSuspend != NULL)
        {
            pHw->pcdCfg.pCallbacks->onSuspend(pHw->pcdCfg.pCbCtx);
        }
    }
    if ((pending & DWC2_GINTSTS_WKUINT) != 0U)
    {
        s_dwc2RegWrite(base, pPlat, DWC2_GINTSTS, DWC2_GINTSTS_WKUINT);
        if (pHw->pcdCfg.pCallbacks != NULL &&
            pHw->pcdCfg.pCallbacks->onResume != NULL)
        {
            pHw->pcdCfg.pCallbacks->onResume(pHw->pcdCfg.pCbCtx);
        }
    }
}
