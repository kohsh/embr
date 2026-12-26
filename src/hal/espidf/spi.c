/**
 * @file spi.c
 * @brief ESP-IDF SPI master + DMA TX HAL implementation (opaque handle).
 *
 * `EMBR_HAL_SPI_2` / `EMBR_HAL_SPI_3` are `SPI2_HOST` / `SPI3_HOST`
 * (general-purpose SPI; SPI0/1 drive the flash). The bus is TX-only, mode 0,
 * MSB first, with no hardware chip select (the display driver drives CS/DC
 * as GPIOs). The clock is the SPI source clock divided by the prescaler.
 * With `dmaTx.bEnabled` the bus gets a GDMA channel (the driver picks it;
 * `controller`/`stream`/`channel` are ignored) and transmitDma() queues one
 * transaction whose completion runs `txCpltCb` in ISR context. Without DMA,
 * blocking transmits go out in FIFO-sized chunks.
 */

/* ==== Application Includes ================================================ */
#include "pin_route.h"

#include <embr/hal/atomic.h>
#include <embr/hal/spi.h>

/* ==== System Includes ===================================================== */
#include <driver/spi_master.h>
#include <freertos/FreeRTOS.h>
#include <soc/soc_caps.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/** @brief Largest single transfer (the interface's length is 16-bit). */
#define ESPIDF_SPI_MAX_TRANSFER (65536)

/* ==== Internal Types ====================================================== */

typedef struct espIdfSpi
{
    spi_host_device_t    host;
    spi_device_handle_t  dev;
    spi_transaction_t    dmaTrans;
    embrHalSpiObj_t     *pOwner;
    embrHalSpiTxCpltFn_t txCpltCb;
    void                *pTxCpltCtx;
    volatile bool        bDmaInFlight;
    bool                 bResultPending;
    bool                 bHasDma;
} espIdfSpi_t;

_Static_assert(
    sizeof(espIdfSpi_t) <= EMBR_HAL_SPI_STORAGE_SIZE,
    "EMBR_HAL_SPI_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(espIdfSpi_t) <= 8U,
    "espIdfSpi_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalSpiObj_t, storage) % 8U) == 0U,
    "embrHalSpiObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static bool s_mapHost(embrHalSpiId_t id, spi_host_device_t *pHost);
static int  s_intrFlags(uint32_t irqPrio);
static void s_postCb(spi_transaction_t *pTrans);
static bool s_reapDma(espIdfSpi_t *pHw, uint32_t timeoutMs);
static bool s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);

/* ==== Static Constants ==================================================== */

static const embrHalSpiOps_t espIdfSpiOps = {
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
    spi_host_device_t host = SPI2_HOST;
    if (pObj == NULL || pCfg == NULL || !s_mapHost(pCfg->spi, &host) ||
        pCfg->maxHz == 0U || !embrHalEspIdfPinIsValid(pCfg->pinSck) ||
        !embrHalEspIdfPinIsValid(pCfg->pinMosi))
    {
        return false;
    }

    espIdfSpi_t *pHw = (espIdfSpi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->host       = host;
    pHw->pOwner     = pObj;
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;
    pHw->bHasDma    = pCfg->bDma;

    const spi_bus_config_t busCfg = {
        .mosi_io_num     = (int)embrHalPinNumber(pCfg->pinMosi),
        .miso_io_num     = -1,
        .sclk_io_num     = (int)embrHalPinNumber(pCfg->pinSck),
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = pHw->bHasDma ? ESPIDF_SPI_MAX_TRANSFER : 0,
        .flags           = SPICOMMON_BUSFLAG_MASTER,
        .intr_flags      = s_intrFlags(pCfg->irqPrio),
    };
    if (spi_bus_initialize(
            host, &busCfg, pHw->bHasDma ? SPI_DMA_CH_AUTO : SPI_DMA_DISABLED
        ) != ESP_OK)
    {
        return false;
    }

    const spi_device_interface_config_t devCfg = {
        .mode           = (uint8_t)pCfg->mode,
        .clock_speed_hz = (int)pCfg->maxHz, // Or the next slower one
        .spics_io_num   = -1,
        .flags          = SPI_DEVICE_HALFDUPLEX,
        .queue_size     = 1,
        .post_cb        = s_postCb,
    };
    if (spi_bus_add_device(host, &devCfg, &pHw->dev) != ESP_OK)
    {
        (void)spi_bus_free(host);
        return false;
    }

    /* The bus driver routes SCK/MOSI through the GPIO matrix. */
    if (!embrHalEspIdfPinTune(
            pCfg->pinSck, EMBR_HAL_GPIO_PULL_NONE, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ) ||
        !embrHalEspIdfPinTune(
            pCfg->pinMosi, EMBR_HAL_GPIO_PULL_NONE,
            EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }

    pObj->iface.pOps = &espIdfSpiOps;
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
    espIdfSpi_t *pHw = (espIdfSpi_t *)pObj->iface.pCtx;
    if (!pHw->bHasDma || !embrHalAtomicLoadBoolAcq(&pHw->bDmaInFlight))
    {
        return;
    }
    embrHalAtomicStoreBoolRel(&pHw->bDmaInFlight, false);
    if (pHw->txCpltCb != NULL)
    {
        pHw->txCpltCb(pHw->pTxCpltCtx);
    }
}

void
embrHalSpiIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    /* The SPI master driver owns the peripheral interrupt. */
    (void)pObj;
}

/* ==== Static Function Implementations ===================================== */

static bool
s_mapHost
(
    embrHalSpiId_t     id,
    spi_host_device_t *pHost
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_2: *pHost = SPI2_HOST; return true;
#if SOC_SPI_PERIPH_NUM > 2
        case EMBR_HAL_SPI_3: *pHost = SPI3_HOST; return true;
#endif
        default: return false;
    }
}

static int
s_intrFlags
(
    uint32_t irqPrio
)
{
    /* NVIC-style priority (lower is more urgent) to an ESP interrupt level. */
    if (irqPrio <= 5U)
    {
        return ESP_INTR_FLAG_LEVEL3;
    }
    if (irqPrio <= 10U)
    {
        return ESP_INTR_FLAG_LEVEL2;
    }
    return ESP_INTR_FLAG_LEVEL1;
}

static void
s_postCb
(
    spi_transaction_t *pTrans
)
{
    if (pTrans != NULL && pTrans->user != NULL)
    {
        embrHalSpiDmaTxIrqHandler((embrHalSpiObj_t *)pTrans->user);
    }
}

static bool
s_reapDma
(
    espIdfSpi_t *pHw,
    uint32_t     timeoutMs
)
{
    if (!pHw->bResultPending)
    {
        return true;
    }
    spi_transaction_t *pDone = NULL;
    const TickType_t   ticks =
        (timeoutMs == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeoutMs);
    if (spi_device_get_trans_result(pHw->dev, &pDone, ticks) != ESP_OK)
    {
        return false;
    }
    pHw->bResultPending = false;
    embrHalAtomicStoreBoolRel(&pHw->bDmaInFlight, false);
    return true;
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
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (pHw == NULL || pHw->dev == NULL || pData == NULL || len == 0U)
    {
        return false;
    }
    /* A queued DMA transfer must finish before a polling one may start. */
    if (!s_reapDma(pHw, timeoutMs))
    {
        return false;
    }

    const size_t chunkMax =
        pHw->bHasDma ? (size_t)len : (size_t)SOC_SPI_MAXIMUM_BUFFER_SIZE;
    size_t sent = 0U;
    while (sent < (size_t)len)
    {
        size_t chunk = (size_t)len - sent;
        if (chunk > chunkMax)
        {
            chunk = chunkMax;
        }
        spi_transaction_t trans;
        memset(&trans, 0, sizeof(trans));
        trans.length    = chunk * 8U;
        trans.tx_buffer = &pData[sent];
        if (spi_device_polling_transmit(pHw->dev, &trans) != ESP_OK)
        {
            return false;
        }
        sent += chunk;
    }
    return true;
}

static bool
s_spiTransmitDma
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len
)
{
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (pHw == NULL || !pHw->bHasDma || pHw->dev == NULL || pData == NULL ||
        len == 0U || embrHalAtomicLoadBoolAcq(&pHw->bDmaInFlight))
    {
        return false;
    }
    /* The previous transfer completed: collect its result without waiting. */
    if (!s_reapDma(pHw, 0U))
    {
        return false;
    }

    memset(&pHw->dmaTrans, 0, sizeof(pHw->dmaTrans));
    pHw->dmaTrans.length    = (size_t)len * 8U;
    pHw->dmaTrans.tx_buffer = pData;
    pHw->dmaTrans.user      = pHw->pOwner;
    embrHalAtomicStoreBoolRel(&pHw->bDmaInFlight, true);
    if (spi_device_queue_trans(pHw->dev, &pHw->dmaTrans, 0U) != ESP_OK)
    {
        embrHalAtomicStoreBoolRel(&pHw->bDmaInFlight, false);
        return false;
    }
    pHw->bResultPending = true;
    return true;
}
