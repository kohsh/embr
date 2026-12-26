/**
 * @file spi.c
 * @brief RP2350 full-duplex SPI master + dual-channel DMA HAL implementation
 *        (opaque handle).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/spi_async.h"
#include "pin_route.h"

#include <embr/hal/spi.h>
#include <embr/hal/system.h>

/* ==== System Includes ===================================================== */
#include <hardware/dma.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <hardware/spi.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

/** @brief Chunk limit matching STM32 so >65535 transfers split in ISR too. */
#define RP2350_SPI_MAX_DMA_CHUNK (65535U)
#define RP2350_SPI_UNIT_COUNT    (2U)

/* ==== Internal Types ====================================================== */

typedef struct rp2350Spi
{
    spi_inst_t       *pSpi;
    embrHalSpiAsync_t async;
    uint32_t          dmaTxChannel;
    uint32_t          dmaRxChannel;
    bool              bHasDma;
    uint8_t           dummyRx;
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
static int              s_spiTxChannels[RP2350_SPI_UNIT_COUNT] = {-1, -1};
static int              s_spiRxChannels[RP2350_SPI_UNIT_COUNT] = {-1, -1};
static bool             s_bDmaIrqRegistered                    = false;

static const uint8_t kDummyTx = 0xFFU;

/* ==== Forward Declarations ================================================ */

static spi_inst_t *s_mapSpi(embrHalSpiId_t id, uint32_t *pIdx);
static void        s_dmaIrq0Handler(void);
static void        s_drainRx(spi_inst_t *pSpi);
static bool        s_armDmaChunk(void *pCtx, const embrHalSpiChunk_t *pChunk);
static void        s_hwStop(void *pCtx);
static bool        s_takeDone(void *pCtx, embrHalStatus_t *pStatus);
static bool        s_timedOut(uint32_t startMs, uint32_t timeoutMs);
static bool        s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);
static embrHalStatus_t s_spiTransfer(
    void          *pCtx,
    const uint8_t *pTx,
    uint8_t       *pRx,
    uint32_t       len,
    uint32_t       timeoutMs
);
static embrHalStatus_t
s_spiStart(void *pCtx, const uint8_t *pTx, uint8_t *pRx, uint32_t len);
static void s_spiCancel(void *pCtx);

/* ==== Static Constants ==================================================== */

static const embrHalSpiAsyncPort_t kAsyncPort = {
    .pIrq     = &embrHalChipIrqPort,
    .arm      = s_armDmaChunk,
    .takeDone = s_takeDone,
    .stop     = s_hwStop,
};

static const embrHalSpiOps_t rp2350SpiOps = {
    .transmit    = s_spiTransmit,
    .transmitDma = s_spiTransmitDma,
    .transfer    = s_spiTransfer,
    .start       = s_spiStart,
    .cancel      = s_spiCancel,
};

/* ==== Public Function Implementations ===================================== */

bool
embrHalSpiCreate
(
    embrHalSpiObj_t          *pObj,
    const embrHalSpiConfig_t *pCfg
)
{
    uint32_t unitIdx = 0U;
    if (pObj == NULL || pCfg == NULL || pCfg->mode > EMBR_HAL_SPI_MODE_3)
    {
        return false;
    }

    spi_inst_t *pSpi = s_mapSpi(pCfg->spi, &unitIdx);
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
    if (embrHalPinIsWired(pCfg->pinMiso) &&
        !embrHalRp2350PinRoute(
            pCfg->pinMiso, GPIO_FUNC_SPI, EMBR_HAL_GPIO_PULL_NONE
        ))
    {
        return false;
    }

    rp2350Spi_t *pHw = (rp2350Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    embrHalSpiAsyncInit(&pHw->async, &kAsyncPort, pHw, pCfg);
    pHw->pSpi = pSpi;

    // The SDK picks the fastest clock that isn't above this one.
    (void)spi_init(pSpi, pCfg->maxHz);
    spi_set_format(
        pSpi, 8U, (pCfg->mode >= EMBR_HAL_SPI_MODE_2) ? SPI_CPOL_1 : SPI_CPOL_0,
        (((uint32_t)pCfg->mode & 1U) != 0U) ? SPI_CPHA_1 : SPI_CPHA_0,
        SPI_MSB_FIRST
    );

    if (pCfg->bDma)
    {
        if (s_spiTxChannels[unitIdx] < 0)
        {
            const int txCh = dma_claim_unused_channel(false);
            if (txCh < 0)
            {
                return false;
            }
            const int rxCh = dma_claim_unused_channel(false);
            if (rxCh < 0)
            {
                dma_channel_unclaim((uint32_t)txCh);
                return false;
            }
            s_spiTxChannels[unitIdx] = txCh;
            s_spiRxChannels[unitIdx] = rxCh;
        }

        pHw->dmaTxChannel = (uint32_t)s_spiTxChannels[unitIdx];
        pHw->dmaRxChannel = (uint32_t)s_spiRxChannels[unitIdx];
        pHw->bHasDma      = true;

        // RX DMA finishes only after the last bit has left the wire and been
        // sampled back, so its IRQ drives completion for both TX-only and
        // full-duplex transfers.
        s_dmaOwners[pHw->dmaRxChannel] = pObj;
        dma_hw->ints0                  = 1UL << pHw->dmaRxChannel;
        dma_channel_set_irq0_enabled(pHw->dmaRxChannel, true);
        dma_channel_set_irq0_enabled(pHw->dmaTxChannel, false);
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
embrHalSpiDmaRxIrqHandler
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
    embrHalSpiAsyncInterrupt(&pHw->async);
}

void
embrHalSpiDmaTxIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    embrHalSpiDmaRxIrqHandler(pObj);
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
    embrHalSpiId_t id,
    uint32_t      *pIdx
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_0: *pIdx = 0U; return spi0;
        case EMBR_HAL_SPI_1: *pIdx = 1U; return spi1;
        default: return NULL;
    }
}

static void
s_dmaIrq0Handler
(
    void
)
{
    const uint32_t pending = dma_hw->ints0;
    for (uint32_t ch = 0U; ch < NUM_DMA_CHANNELS; ++ch)
    {
        if (((pending & (1UL << ch)) != 0U) && (s_dmaOwners[ch] != NULL))
        {
            embrHalSpiDmaRxIrqHandler(s_dmaOwners[ch]);
        }
    }
}

static void
s_drainRx
(
    spi_inst_t *pSpi
)
{
    while (spi_is_readable(pSpi))
    {
        (void)spi_get_hw(pSpi)->dr;
    }
    spi_get_hw(pSpi)->icr = SPI_SSPICR_RORIC_BITS;
}

static bool
s_armDmaChunk
(
    void                    *pCtx,
    const embrHalSpiChunk_t *pChunk
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    s_drainRx(pHw->pSpi);

    dma_channel_config rxCfg =
        dma_channel_get_default_config(pHw->dmaRxChannel);
    channel_config_set_transfer_data_size(&rxCfg, DMA_SIZE_8);
    channel_config_set_dreq(&rxCfg, spi_get_dreq(pHw->pSpi, false));
    channel_config_set_read_increment(&rxCfg, false);
    channel_config_set_write_increment(&rxCfg, pChunk->pRx != NULL);
    dma_channel_configure(
        pHw->dmaRxChannel, &rxCfg,
        (pChunk->pRx != NULL) ? (void *)pChunk->pRx : (void *)&pHw->dummyRx,
        &spi_get_hw(pHw->pSpi)->dr, pChunk->len, false
    );

    dma_channel_config txCfg =
        dma_channel_get_default_config(pHw->dmaTxChannel);
    channel_config_set_transfer_data_size(&txCfg, DMA_SIZE_8);
    channel_config_set_dreq(&txCfg, spi_get_dreq(pHw->pSpi, true));
    channel_config_set_read_increment(&txCfg, pChunk->pTx != NULL);
    channel_config_set_write_increment(&txCfg, false);
    dma_channel_configure(
        pHw->dmaTxChannel, &txCfg, &spi_get_hw(pHw->pSpi)->dr,
        (pChunk->pTx != NULL) ? (const void *)pChunk->pTx
                              : (const void *)&kDummyTx,
        pChunk->len, false
    );

    dma_hw->ints0 = 1UL << pHw->dmaRxChannel;
    dma_start_channel_mask(
        (1UL << pHw->dmaRxChannel) | (1UL << pHw->dmaTxChannel)
    );
    return true;
}

static void
s_hwStop
(
    void *pCtx
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (!pHw->bHasDma)
    {
        return;
    }
    const uint32_t mask =
        (1UL << pHw->dmaTxChannel) | (1UL << pHw->dmaRxChannel);
    dma_hw->abort = mask;
    while ((dma_hw->abort & mask) != 0U)
    {
    }
    while (dma_channel_is_busy(pHw->dmaTxChannel) ||
           dma_channel_is_busy(pHw->dmaRxChannel))
    {
    }
    dma_hw->ints0 = mask;
    while (spi_is_busy(pHw->pSpi))
    {
    }
    s_drainRx(pHw->pSpi);
}

/** @brief The receiving channel ends last, once the last bit has come back. */
static bool
s_takeDone
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    const rp2350Spi_t *pHw  = (const rp2350Spi_t *)pCtx;
    const uint32_t     mask = 1UL << pHw->dmaRxChannel;
    if ((dma_hw->ints0 & mask) == 0U)
    {
        return false;
    }
    dma_hw->ints0 = mask;
    *pStatus      = EMBR_HAL_OK;
    return true;
}

static bool
s_timedOut
(
    uint32_t startMs,
    uint32_t timeoutMs
)
{
    return timeoutMs != EMBR_HAL_WAIT_FOREVER &&
           (embrHalSystemGetTickMs() - startMs) >= timeoutMs;
}

static embrHalStatus_t
s_spiTransfer
(
    void          *pCtx,
    const uint8_t *pTx,
    uint8_t       *pRx,
    uint32_t       len,
    uint32_t       timeoutMs
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (pHw == NULL || pHw->pSpi == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!embrHalSpiAsyncBeginBlocking(&pHw->async))
    {
        return EMBR_HAL_BUSY;
    }

    spi_inst_t    *pSpi    = pHw->pSpi;
    const uint32_t startMs = embrHalSystemGetTickMs();
    s_drainRx(pSpi);

    embrHalStatus_t status = EMBR_HAL_OK;
    for (uint32_t i = 0U; i < len; ++i)
    {
        while (!spi_is_writable(pSpi))
        {
            if (s_timedOut(startMs, timeoutMs))
            {
                status = EMBR_HAL_TIMEOUT;
                break;
            }
        }
        if (status != EMBR_HAL_OK)
        {
            break;
        }
        spi_get_hw(pSpi)->dr = (pTx != NULL) ? pTx[i] : 0xFFU;

        while (!spi_is_readable(pSpi))
        {
            if (s_timedOut(startMs, timeoutMs))
            {
                status = EMBR_HAL_TIMEOUT;
                break;
            }
        }
        if (status != EMBR_HAL_OK)
        {
            break;
        }
        const uint8_t byte = (uint8_t)spi_get_hw(pSpi)->dr;
        if (pRx != NULL)
        {
            pRx[i] = byte;
        }
    }

    if (status == EMBR_HAL_OK)
    {
        while (spi_is_busy(pSpi))
        {
            if (s_timedOut(startMs, timeoutMs))
            {
                status = EMBR_HAL_TIMEOUT;
                break;
            }
        }
    }
    s_drainRx(pSpi);
    embrHalSpiAsyncEndBlocking(&pHw->async);
    return status;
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
    if (pData == NULL || len == 0U)
    {
        return false;
    }
    return s_spiTransfer(pCtx, pData, NULL, (uint32_t)len, timeoutMs) ==
           EMBR_HAL_OK;
}

static embrHalStatus_t
s_spiStart
(
    void          *pCtx,
    const uint8_t *pTx,
    uint8_t       *pRx,
    uint32_t       len
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (pHw == NULL || pHw->pSpi == NULL || len == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (!pHw->bHasDma)
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    const embrHalSpiChunk_t all = {.pTx = pTx, .pRx = pRx, .len = len};
    return embrHalSpiAsyncStart(
        &pHw->async, &all, RP2350_SPI_MAX_DMA_CHUNK, false
    );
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
        len == 0U)
    {
        return false;
    }
    const embrHalSpiChunk_t all = {.pTx = pData, .pRx = NULL, .len = len};
    return embrHalSpiAsyncStart(
               &pHw->async, &all, RP2350_SPI_MAX_DMA_CHUNK, true
           ) == EMBR_HAL_OK;
}

static void
s_spiCancel
(
    void *pCtx
)
{
    rp2350Spi_t *pHw = (rp2350Spi_t *)pCtx;
    if (pHw == NULL || pHw->pSpi == NULL)
    {
        return;
    }
    embrHalSpiAsyncCancel(&pHw->async);
}
