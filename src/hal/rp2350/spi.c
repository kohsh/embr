/**
 * @file spi.c
 * @brief RP2350 SPI master + DMA TX HAL implementation (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/spi.h>

/* ==== System Includes ===================================================== */
#include <hardware/clocks.h>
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
static uint32_t    s_mapPrescalerDiv(embrHalSpiPrescaler_t prescaler);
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

    embrHalGpioAfPin_t sckPin  = pCfg->pinSck;
    embrHalGpioAfPin_t mosiPin = pCfg->pinMosi;
    if (sckPin.alternate == 0U)
    {
        sckPin.alternate = (uint8_t)GPIO_FUNC_SPI;
    }
    if (mosiPin.alternate == 0U)
    {
        mosiPin.alternate = (uint8_t)GPIO_FUNC_SPI;
    }
    if (!embrHalGpioConfigureAf(&sckPin) || !embrHalGpioConfigureAf(&mosiPin))
    {
        return false;
    }

    rp2350Spi_t *pHw = (rp2350Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->pSpi       = pSpi;
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;

    uint32_t periHz = clock_get_hz(clk_peri);
    if (periHz == 0U)
    {
        periHz = 150000000UL;
    }
    const uint32_t baud = periHz / s_mapPrescalerDiv(pCfg->prescaler);
    (void)spi_init(pSpi, (baud > 0U) ? baud : 1000000UL);
    spi_set_format(pSpi, 8U, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    if (pCfg->dmaTx.bEnabled)
    {
        int ch = -1;
        if ((pCfg->dmaTx.stream < NUM_DMA_CHANNELS) &&
            !dma_channel_is_claimed(pCfg->dmaTx.stream))
        {
            dma_channel_claim(pCfg->dmaTx.stream);
            ch = (int)pCfg->dmaTx.stream;
        }
        else
        {
            ch = dma_claim_unused_channel(false);
        }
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

static uint32_t
s_mapPrescalerDiv
(
    embrHalSpiPrescaler_t prescaler
)
{
    switch (prescaler)
    {
        case EMBR_HAL_SPI_PRESCALER_2: return 2U;
        case EMBR_HAL_SPI_PRESCALER_4: return 4U;
        case EMBR_HAL_SPI_PRESCALER_8: return 8U;
        case EMBR_HAL_SPI_PRESCALER_16: return 16U;
        case EMBR_HAL_SPI_PRESCALER_32: return 32U;
        case EMBR_HAL_SPI_PRESCALER_64: return 64U;
        case EMBR_HAL_SPI_PRESCALER_128: return 128U;
        case EMBR_HAL_SPI_PRESCALER_256: return 256U;
        default: return 8U;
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
