/**
 * @file dwc2_internal.h
 * @brief Shared Synopsys DWC2 register offsets, bitfields, and MMIO helpers.
 */
#pragma once

/* ==== Library Includes ==================================================== */
#include <embr/hal/atomic.h>
#include <embr/lite/dwc2/dwc2.h>

/* ==== Register Offsets ==================================================== */

#define DWC2_GAHBCFG     (0x008U)
#define DWC2_GUSBCFG     (0x00CU)
#define DWC2_GRSTCTL     (0x010U)
#define DWC2_GINTSTS     (0x014U)
#define DWC2_GINTMSK     (0x018U)
#define DWC2_GRXSTSP     (0x020U)
#define DWC2_GRXFSIZ     (0x024U)
#define DWC2_DIEPTXF0    (0x028U)
#define DWC2_GCCFG       (0x038U)
#define DWC2_CID         (0x03CU)
#define DWC2_DIEPTXF(n)  (0x104U + (4U * ((uint32_t)(n) - 1U)))
#define DWC2_DCFG        (0x800U)
#define DWC2_DCTL        (0x804U)
#define DWC2_DSTS        (0x808U)
#define DWC2_DIEPMSK     (0x810U)
#define DWC2_DOEPMSK     (0x814U)
#define DWC2_DAINT       (0x818U)
#define DWC2_DAINTMSK    (0x81CU)
#define DWC2_DIEPCTL(n)  (0x900U + (0x20U * (uint32_t)(n)))
#define DWC2_DIEPINT(n)  (0x908U + (0x20U * (uint32_t)(n)))
#define DWC2_DIEPTSIZ(n) (0x910U + (0x20U * (uint32_t)(n)))
#define DWC2_DOEPCTL(n)  (0xB00U + (0x20U * (uint32_t)(n)))
#define DWC2_DOEPINT(n)  (0xB08U + (0x20U * (uint32_t)(n)))
#define DWC2_DOEPTSIZ(n) (0xB10U + (0x20U * (uint32_t)(n)))
#define DWC2_PCGCCTL     (0xE00U)
#define DWC2_FIFO(n)     (0x1000U + (0x1000U * (uint32_t)(n)))

/* ==== Register Bits ======================================================= */

#define DWC2_GAHBCFG_GINT (1UL << 0U)

#define DWC2_GUSBCFG_PHYSEL   (1UL << 6U)
#define DWC2_GUSBCFG_TRDT_POS (10U)
#define DWC2_GUSBCFG_TRDT_MSK (0xFUL << 10U)
#define DWC2_GUSBCFG_FHMOD    (1UL << 29U)
#define DWC2_GUSBCFG_FDMOD    (1UL << 30U)

#define DWC2_GRSTCTL_CSRST      (1UL << 0U)
#define DWC2_GRSTCTL_RXFFLSH    (1UL << 4U)
#define DWC2_GRSTCTL_TXFFLSH    (1UL << 5U)
#define DWC2_GRSTCTL_TXFNUM_POS (6U)
#define DWC2_GRSTCTL_AHBIDL     (1UL << 31U)

#define DWC2_GINTSTS_RXFLVL  (1UL << 4U)
#define DWC2_GINTSTS_USBSUSP (1UL << 11U)
#define DWC2_GINTSTS_USBRST  (1UL << 12U)
#define DWC2_GINTSTS_ENUMDNE (1UL << 13U)
#define DWC2_GINTSTS_IEPINT  (1UL << 18U)
#define DWC2_GINTSTS_OEPINT  (1UL << 19U)
#define DWC2_GINTSTS_WKUINT  (1UL << 31U)

#define DWC2_PKT_OUT_DATA   (2U)
#define DWC2_PKT_SETUP_DATA (6U)

#define DWC2_DCFG_DSPD_FS_INT (0x3UL)
/** DCFG.DSPD: full speed through a high-speed (UTMI/ULPI) PHY. */
#define DWC2_DCFG_DSPD_FS_HS_PHY (0x1UL)
#define DWC2_DCFG_DAD_POS        (4U)
#define DWC2_DCFG_DAD_MSK        (0x7FUL << 4U)

#define DWC2_DCTL_RWUSIG (1UL << 0U)
#define DWC2_DCTL_SDIS   (1UL << 1U)
#define DWC2_DCTL_CGINAK (1UL << 8U)

#define DWC2_DIEPMSK_XFRCM (1UL << 0U)
#define DWC2_DOEPMSK_XFRCM (1UL << 0U)
#define DWC2_DOEPMSK_STUPM (1UL << 3U)

#define DWC2_DEPCTL_MPSIZ_MSK      (0x7FFUL)
#define DWC2_DEPCTL_USBAEP         (1UL << 15U)
#define DWC2_DEPCTL_EPTYP_POS      (18U)
#define DWC2_DEPCTL_EPTYP_MSK      (0x3UL << 18U)
#define DWC2_DEPCTL_STALL          (1UL << 21U)
#define DWC2_DEPCTL_TXFNUM_POS     (22U)
#define DWC2_DEPCTL_TXFNUM_MSK     (0xFUL << 22U)
#define DWC2_DEPCTL_CNAK           (1UL << 26U)
#define DWC2_DEPCTL_SNAK           (1UL << 27U)
#define DWC2_DEPCTL_SD0PID_SEVNFRM (1UL << 28U)
#define DWC2_DEPCTL_EPDIS          (1UL << 30U)
#define DWC2_DEPCTL_EPENA          (1UL << 31U)

#define DWC2_DIEPINT_XFRC (1UL << 0U)
#define DWC2_DOEPINT_XFRC (1UL << 0U)
#define DWC2_DOEPINT_STUP (1UL << 3U)

#define DWC2_EPINT_ALL    (0xFB7FUL)
#define DWC2_ALL_TX_FIFOS (0x10U)
#define DWC2_WAIT_POLLS   (200000UL)

/* ==== Inline Register Accessors =========================================== */

static inline uint32_t
s_dwc2RegRead(
    uintptr_t                     base,
    const embrLiteDwc2Platform_t *pPlatform,
    uint32_t                      offset
)
{
    const uintptr_t addr = base + (uintptr_t)offset;
    if (pPlatform != NULL && pPlatform->regRead != NULL)
    {
        return pPlatform->regRead(pPlatform->pCtx, addr);
    }
    return *(const volatile uint32_t *)addr;
}

static inline void
s_dwc2RegWrite(
    uintptr_t                     base,
    const embrLiteDwc2Platform_t *pPlatform,
    uint32_t                      offset,
    uint32_t                      value
)
{
    const uintptr_t addr = base + (uintptr_t)offset;
    if (pPlatform != NULL && pPlatform->regWrite != NULL)
    {
        pPlatform->regWrite(pPlatform->pCtx, addr, value);
        return;
    }
    *(volatile uint32_t *)addr = value;
}

static inline bool
s_dwc2RegWait(
    uintptr_t                     base,
    const embrLiteDwc2Platform_t *pPlatform,
    uint32_t                      offset,
    uint32_t                      mask,
    uint32_t                      want
)
{
    for (uint32_t i = 0U; i < DWC2_WAIT_POLLS; ++i)
    {
        if ((s_dwc2RegRead(base, pPlatform, offset) & mask) == want)
        {
            return true;
        }
    }
    return false;
}

static inline void
s_dwc2DelayMs(
    const embrLiteDwc2Platform_t *pPlatform,
    uint32_t                      ms
)
{
    if (pPlatform != NULL && pPlatform->delayMs != NULL)
    {
        pPlatform->delayMs(pPlatform->pCtx, ms);
    }
}

static inline void
s_dwc2FlushTx(
    uintptr_t                     base,
    const embrLiteDwc2Platform_t *pPlatform,
    uint32_t                      fifoNum
)
{
    s_dwc2RegWrite(
        base, pPlatform, DWC2_GRSTCTL,
        DWC2_GRSTCTL_TXFFLSH | (fifoNum << DWC2_GRSTCTL_TXFNUM_POS)
    );
    (void)s_dwc2RegWait(
        base, pPlatform, DWC2_GRSTCTL, DWC2_GRSTCTL_TXFFLSH, 0U
    );
}

static inline void
s_dwc2FlushRx(
    uintptr_t                     base,
    const embrLiteDwc2Platform_t *pPlatform
)
{
    s_dwc2RegWrite(base, pPlatform, DWC2_GRSTCTL, DWC2_GRSTCTL_RXFFLSH);
    (void)s_dwc2RegWait(
        base, pPlatform, DWC2_GRSTCTL, DWC2_GRSTCTL_RXFFLSH, 0U
    );
}

static inline bool
s_dwc2CoreInit(
    const embrLiteDwc2Config_t   *pCfg,
    const embrLiteDwc2Platform_t *pPlatform
)
{
    const uintptr_t base = pCfg->baseAddr;
    uint32_t        gahb = s_dwc2RegRead(base, pPlatform, DWC2_GAHBCFG);
    s_dwc2RegWrite(base, pPlatform, DWC2_GAHBCFG, gahb & ~DWC2_GAHBCFG_GINT);

    if (pCfg->bInternalPhy)
    {
        uint32_t gusb = s_dwc2RegRead(base, pPlatform, DWC2_GUSBCFG);
        s_dwc2RegWrite(
            base, pPlatform, DWC2_GUSBCFG, gusb | DWC2_GUSBCFG_PHYSEL
        );
    }

    if (!s_dwc2RegWait(
            base, pPlatform, DWC2_GRSTCTL, DWC2_GRSTCTL_AHBIDL,
            DWC2_GRSTCTL_AHBIDL
        ))
    {
        return false;
    }

    uint32_t grst = s_dwc2RegRead(base, pPlatform, DWC2_GRSTCTL);
    s_dwc2RegWrite(base, pPlatform, DWC2_GRSTCTL, grst | DWC2_GRSTCTL_CSRST);
    if (!s_dwc2RegWait(base, pPlatform, DWC2_GRSTCTL, DWC2_GRSTCTL_CSRST, 0U))
    {
        return false;
    }

    if (pCfg->gccfgValue != 0U)
    {
        s_dwc2RegWrite(base, pPlatform, DWC2_GCCFG, pCfg->gccfgValue);
    }

    const uint32_t trdt = (pCfg->trdt != 0U) ? (uint32_t)pCfg->trdt : 6UL;
    uint32_t       gusb = s_dwc2RegRead(base, pPlatform, DWC2_GUSBCFG);
    gusb = (gusb & ~(DWC2_GUSBCFG_FHMOD | DWC2_GUSBCFG_TRDT_MSK)) |
           DWC2_GUSBCFG_FDMOD | (trdt << DWC2_GUSBCFG_TRDT_POS);
    s_dwc2RegWrite(base, pPlatform, DWC2_GUSBCFG, gusb);
    s_dwc2DelayMs(pPlatform, 25U);

    s_dwc2RegWrite(base, pPlatform, DWC2_PCGCCTL, 0U);
    uint32_t dcfg = s_dwc2RegRead(base, pPlatform, DWC2_DCFG);
    /* The stack is full speed only: never let a high-speed PHY negotiate
     * high speed. */
    dcfg &= ~DWC2_DCFG_DSPD_FS_INT;
    if (pCfg->bInternalPhy || !pCfg->bHighSpeedCore)
    {
        dcfg |= DWC2_DCFG_DSPD_FS_INT;
    }
    else
    {
        dcfg |= DWC2_DCFG_DSPD_FS_HS_PHY;
    }
    s_dwc2RegWrite(base, pPlatform, DWC2_DCFG, dcfg);

    uint32_t dctl = s_dwc2RegRead(base, pPlatform, DWC2_DCTL);
    s_dwc2RegWrite(base, pPlatform, DWC2_DCTL, dctl | DWC2_DCTL_SDIS);

    uint32_t offset = pCfg->rxFifoWords;
    s_dwc2RegWrite(base, pPlatform, DWC2_GRXFSIZ, offset);
    s_dwc2RegWrite(
        base, pPlatform, DWC2_DIEPTXF0,
        ((uint32_t)pCfg->txFifoWords[0] << 16U) | offset
    );
    offset += pCfg->txFifoWords[0];
    for (uint32_t i = 1U; i < 4U; ++i)
    {
        if (pCfg->txFifoWords[i] > 0U)
        {
            s_dwc2RegWrite(
                base, pPlatform, DWC2_DIEPTXF(i),
                ((uint32_t)pCfg->txFifoWords[i] << 16U) | offset
            );
            offset += pCfg->txFifoWords[i];
        }
    }

    s_dwc2FlushTx(base, pPlatform, DWC2_ALL_TX_FIFOS);
    s_dwc2FlushRx(base, pPlatform);

    s_dwc2RegWrite(base, pPlatform, DWC2_GINTMSK, 0U);
    s_dwc2RegWrite(base, pPlatform, DWC2_GINTSTS, 0xBFFFFFFFUL);
    s_dwc2RegWrite(
        base, pPlatform, DWC2_GINTMSK,
        DWC2_GINTSTS_USBRST | DWC2_GINTSTS_ENUMDNE | DWC2_GINTSTS_USBSUSP |
            DWC2_GINTSTS_WKUINT | DWC2_GINTSTS_RXFLVL | DWC2_GINTSTS_IEPINT |
            DWC2_GINTSTS_OEPINT
    );
    return true;
}
