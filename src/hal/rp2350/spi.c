/**
 * @file spi.c
 * @brief RP2350 SPI master + DMA TX HAL implementation (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/spi.h>

/* ==== System Includes ===================================================== */
#include <hardware/dma.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/spi.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct rp2350Spi
{
    spi_inst_t          *pSpi;
    uint32_t             dmaChannel;
    bool                 bHasDma;
    embrHalSpiTxCpltFn_t txCpltCb;
    void                *pTxCpltCtx;
} rp2350Spi_t;

_Static_assert(
    sizeof(rp2350Spi_t) <= EMBR_HAL_SPI_STORAGE_SIZE,
    "EMBR_HAL_SPI_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(rp2350Spi_t) <= 8U,
    "rp2350Spi_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalSpiObj_t, storage) % 8U) == 0U,
    "embrHalSpiObj_t.storage must be 8-byte aligned"
);

/* ==== Private Variables =================================================== */

static embrHalSpiObj_t *s_dmaOwners[NUM_DMA_CHANNELS];
static bool             s_bDmaIrqRegistered = false;

/* ==== Forward Declarations ================================================ */

static spi_inst_t *s_mapSpi(embrHalSpiId_t id);
static void        s_dmaIrq0Handler(void);
static bool        s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);

/* ==== Static Constants ==================================================== */

static const embrHalSpiOps_t rp2350SpiOps = {
    .transmit    = s_spiTransmit,
    .transmitDma = s_spiTransmitDma,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalSpiCreate
(
    embrHalSpiObj_t          *pObj,
    const embrHalSpiConfig_t *pCfg
)
{
    if (pObj == NULL || pCfg == NULL)
    {
        return false;
    }

    spi_inst_t *pSpi = s_mapSpi(pCfg->spi);
    if (pSpi == NULL)
    {
        return false;
    }

    if (pCfg->maxHz == 0U ||
        !embrHalRp2350PinRoute(
            pCfg->pinSck, GPIO_FUNC_SPI, EMBR_HAL_GPIO_PULL_NONE
        ) ||
        !embrHalRp2350PinRoute(
            pCfg->pinMosi, GPIO_FUNC_SPI, EMBR_HAL_GPIO_PULL_NONE
        ))
    {
        return false;
    }

    rp2350Spi_t *pHw = (rp2350Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pSpi       = pSpi;
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;

    // The SDK picks the fastest clock that isn't above this one.
    (void)spi_init(pSpi, pCfg->maxHz);
    spi_set_format(
        pSpi, 8U, (pCfg->mode >= EMBR_HAL_SPI_MODE_2) ? SPI_CPOL_1 : SPI_CPOL_0,
        (((uint32_t)pCfg->mode & 1U) != 0U) ? SPI_CPHA_1 : SPI_CPHA_0,
        SPI_MSB_FIRST
    );

    if (pCfg->bDma)
    {
        const int ch = dma_claim_unused_channel(false);
        if (ch < 0)
        {
            return false;
        }

        pHw->dmaChannel = (uint32_t)ch;
        pHw->bHasDma    = true;

        dma_channel_config c = dma_channel_get_default_config(pHw->dmaChannel);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_8);
        channel_config_set_dreq(&c, spi_get_dreq(pSpi, true));
        channel_config_set_read_increment(&c, true);
        channel_config_set_write_increment(&c, false);
        dma_channel_configure(
            pHw->dmaChannel, &c, &spi_get_hw(pSpi)->dr, NULL, 0U, false
        );

        s_dmaOwners[pHw->dmaChannel] = pObj;
        dma_hw->ints0                = 1UL << pHw->dmaChannel;
        dma_channel_set_irq0_enabled(pHw->dmaChannel, true);
        if (!s_bDmaIrqRegistered)
        {
            s_bDmaIrqRegistered = true;
            irq_set_exclusive_handler(DMA_IRQ_0, s_dmaIrq0Handler);
            irq_set_enabled(DMA_IRQ_0, true);
        }
    }

    pObj->iface.pOps = &rp2350SpiOps;
    pObj->iface.pCtx = pHw;
    EMBR_HAL_LOCK_BIND(pObj);
    return true;
}

void
embrHalSpiDmaTxIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    rp2350Spi_t *pHw = (rp2350Spi_t *)pObj->iface.pCtx;
    if (!pHw->bHasDma)
    {
        return;
    }
    const uint32_t mask = 1UL << pHw->dmaChannel;
    if ((dma_hw->ints0 & mask) != 0U)
    {
        dma_hw->ints0 = mask;
        if (pHw->txCpltCb != NULL)
        {
            pHw->txCpltCb(pHw->pTxCpltCtx);
        }
    }
}

void
embrHalSpiIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    (void)pObj;
}

/* ==== Static Function Implementations ===================================== */

static spi_inst_t *
s_mapSpi
(
    embrHalSpiId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_0: return spi0;
        case EMBR_HAL_SPI_1: return spi1;
        default: return NULL;
    }
}

static void
s_dmaIrq0Handler
(
    void
)
{
    for (uint32_t ch = 0U; ch < NUM_DMA_CHANNELS; ++ch)
    {
        if (((dma_hw->ints0 & (1UL << ch)) != 0U) && (s_dmaOwners[ch] != NULL))
        {
            embrHalSpiDmaTxIrqHandler(s_dmaOwners[ch]);
        }
    }
}

static bool
s_spiTransmit
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
)
{
    (void)timeoutMs;
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (pHw == NULL || pHw->pSpi == NULL || pData == NULL || len == 0U)
    {
        return false;
    }
    return spi_write_blocking(pHw->pSpi, pData, len) == (int)len;
}

static bool
s_spiTransmitDma
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (pHw == NULL || !pHw->bHasDma || pHw->pSpi == NULL || pData == NULL ||
        len == 0U || dma_channel_is_busy(pHw->dmaChannel))
    {
        return false;
    }
    dma_channel_transfer_from_buffer_now(pHw->dmaChannel, pData, (uint32_t)len);
    return true;
}
