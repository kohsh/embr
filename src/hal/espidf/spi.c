/**
 * @file spi.c
 * @brief ESP-IDF full-duplex SPI master + GDMA HAL implementation (opaque
 *        handle, ISR-safe chaining, direct `spi_hal`/`spi_ll` + GDMA).
 *
 * Uses `spicommon` for peripheral claiming, GPIO routing and GDMA allocation,
 * then drives `spi_hal`/`spi_ll` and the SPI `TRANS_DONE` interrupt directly
 * (mirroring `espidf/uart.c`). That gives zero heap allocations during
 * transfers, ISR-safe chaining from `doneCb`, chunk splitting in the interrupt,
 * and cross-core safe cancellation on both ESP32-P4 and ESP32-S3.
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/spi_async.h"
#include "pin_route.h"

#include <embr/hal/atomic.h>
#include <embr/hal/spi.h>

/* ==== System Includes ===================================================== */
#include <driver/spi_common.h>
#include <esp_clk_tree.h>
#include <esp_intr_alloc.h>
#include <esp_private/gdma.h>
#include <esp_private/periph_ctrl.h>
#include <esp_private/spi_common_internal.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <hal/spi_hal.h>
#include <hal/spi_ll.h>
#include <soc/soc_caps.h>
#if SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
#include <esp_cache.h>
_Static_assert(
    CONFIG_CACHE_L1_CACHE_LINE_SIZE <= EMBR_HAL_DMA_ALIGN,
    "EMBR_HAL_DMA_ALIGN is shorter than a cache line"
);
#endif

/* ==== Standard Library Includes =========================================== */
#include <stdalign.h>
#include <stddef.h>
#include <string.h>

/* ==== Internal Macros ===================================================== */

/** @brief The most the SPI does in one go: it counts bits, up to 2^18. */
#define ESPIDF_SPI_MAX_DMA_CHUNK (32768U)
/** @brief What the DMA's descriptors are made for, in each direction. */
#define ESPIDF_SPI_DMA_DESC_BYTES ((int)ESPIDF_SPI_MAX_DMA_CHUNK)
/** @brief Size of constant 0xFF buffer used when pTx == NULL in DMA mode. */
#define ESPIDF_SPI_DUMMY_TX_BYTES (256U)
/** @brief Without data to send, a descriptor sends s_dummyTxBuf once; there are 9. */
#define ESPIDF_SPI_MAX_NULL_TX_CHUNK (8U * ESPIDF_SPI_DUMMY_TX_BYTES)

/* ==== Internal Types ====================================================== */

typedef struct espIdfSpiHostSlot
{
    bool           bClaimed;
    spi_dma_ctx_t *pDmaCtx;
    intr_handle_t  intr;
} espIdfSpiHostSlot_t;

typedef struct espIdfSpi
{
    spi_host_device_t    host;
    spi_hal_context_t    hal;
    spi_hal_dev_config_t devCfg;
    spi_dma_ctx_t       *pDmaCtx;
    intr_handle_t        intr;
    embrHalSpiAsync_t    async;
    bool                 bHasDma;
    uint32_t             maxChunk;
    uint8_t             *pActiveRx;
    uint32_t             activeRxLen;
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

/* ==== Static Variables ==================================================== */

static espIdfSpiHostSlot_t s_hosts[SOC_SPI_PERIPH_NUM];

/** @brief Cache-line-aligned 0xFF source buffer for DMA transfers with pTx=NULL. */
static alignas(64) uint8_t s_dummyTxBuf[ESPIDF_SPI_DUMMY_TX_BYTES];
static bool s_bDummyTxInit = false;

/* ==== Forward Declarations ================================================ */

static bool s_mapHost(embrHalSpiId_t id, spi_host_device_t *pHost);
static int  s_intrFlags(uint32_t irqPrio);
static void s_spiIsr(void *pArg);
static void s_setupDummyTxLink(spi_dma_desc_t *pDesc, uint32_t len);
static bool s_armDmaChunk(void *pCtx, const embrHalSpiChunk_t *pChunk);
static void s_hwStop(void *pCtx);
static bool s_takeDone(void *pCtx, embrHalStatus_t *pStatus);
static void s_syncRxCache(uint8_t *pRx, uint32_t len);
static bool s_isCacheAligned(const uint8_t *pRx, uint32_t len);
static bool s_spiTransmit(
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

static const embrHalSpiOps_t espIdfSpiOps = {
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
    spi_host_device_t host = SPI2_HOST;
    if (pObj == NULL || pCfg == NULL || !s_mapHost(pCfg->spi, &host) ||
        pCfg->maxHz == 0U || pCfg->mode > EMBR_HAL_SPI_MODE_3 ||
        !embrHalEspIdfPinIsValid(pCfg->pinSck) ||
        !embrHalEspIdfPinIsValid(pCfg->pinMosi))
    {
        return false;
    }
    const bool bHasMiso = embrHalPinIsWired(pCfg->pinMiso);
    if (bHasMiso && !embrHalEspIdfPinIsValid(pCfg->pinMiso))
    {
        return false;
    }

    if (!s_bDummyTxInit)
    {
        memset(s_dummyTxBuf, 0xFF, sizeof(s_dummyTxBuf));
#if SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
        (void)esp_cache_msync(
            s_dummyTxBuf, sizeof(s_dummyTxBuf), ESP_CACHE_MSYNC_FLAG_DIR_C2M
        );
#endif
        s_bDummyTxInit = true;
    }

    espIdfSpiHostSlot_t *pSlot = &s_hosts[host];
    if (pSlot->intr != NULL)
    {
        (void)esp_intr_disable(pSlot->intr);
        (void)esp_intr_free(pSlot->intr);
        pSlot->intr = NULL;
    }

    if (!pSlot->bClaimed)
    {
        if (!spicommon_periph_claim(host, "embr_hal_spi"))
        {
            return false;
        }
        pSlot->bClaimed = true;
    }

    const spi_bus_config_t busCfg = {
        .mosi_io_num     = (int)embrHalPinNumber(pCfg->pinMosi),
        .miso_io_num     = bHasMiso ? (int)embrHalPinNumber(pCfg->pinMiso) : -1,
        .sclk_io_num     = (int)embrHalPinNumber(pCfg->pinSck),
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = ESPIDF_SPI_DMA_DESC_BYTES,
        .flags           = SPICOMMON_BUSFLAG_MASTER,
        .intr_flags      = s_intrFlags(pCfg->irqPrio),
    };
    uint32_t busFlags = 0U;
    if (spicommon_bus_initialize_io(
            host, &busCfg, SPICOMMON_BUSFLAG_MASTER, &busFlags
        ) != ESP_OK)
    {
        return false;
    }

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
    if (bHasMiso && !embrHalEspIdfPinTune(
                        pCfg->pinMiso, EMBR_HAL_GPIO_PULL_NONE,
                        EMBR_HAL_GPIO_SPEED_VERY_HIGH
                    ))
    {
        return false;
    }

    if (pCfg->bDma && pSlot->pDmaCtx == NULL)
    {
        spi_dma_ctx_t *pDmaCtx = NULL;
        if (spicommon_dma_chan_alloc(host, SPI_DMA_CH_AUTO, &pDmaCtx) != ESP_OK)
        {
            return false;
        }
        int actualMax = 0;
        if (spicommon_dma_desc_alloc(
                pDmaCtx, ESPIDF_SPI_DMA_DESC_BYTES, &actualMax
            ) != ESP_OK)
        {
            (void)spicommon_dma_chan_free(pDmaCtx);
            return false;
        }
        pSlot->pDmaCtx = pDmaCtx;
    }

    espIdfSpi_t *pHw = (espIdfSpi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    embrHalSpiAsyncInit(&pHw->async, &kAsyncPort, pHw, pCfg);
    pHw->host     = host;
    pHw->pDmaCtx  = pCfg->bDma ? pSlot->pDmaCtx : NULL;
    pHw->bHasDma  = pCfg->bDma;
    pHw->maxChunk = ESPIDF_SPI_MAX_DMA_CHUNK;

    PERIPH_RCC_ATOMIC()
    {
        spi_ll_enable_clock(host, true);
    }
    spi_hal_init(&pHw->hal, (uint32_t)host);
    pHw->hal.dma_enabled = pCfg->bDma;

    uint32_t                 srcHz  = 0U;
    const spi_clock_source_t clkSrc = SPI_CLK_SRC_DEFAULT;
    uint32_t                 srcDiv = 1U;
    (void)esp_clk_tree_src_get_freq_hz(
        (soc_module_clk_t)clkSrc, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED, &srcHz
    );
    if (srcHz == 0U)
    {
        srcHz = 80000000U;
    }
#if SPI_LL_SUPPORT_CLK_SRC_PRE_DIV
    // Bring source clock into range when maxHz is low (e.g. < 200 kHz).
    while ((srcHz / srcDiv) > (pCfg->maxHz * 512U) && srcDiv < 16U)
    {
        srcDiv *= 2U;
    }
    PERIPH_RCC_ATOMIC()
    {
        spi_ll_clk_source_pre_div(pHw->hal.hw, srcDiv, 1U);
    }
    srcHz /= srcDiv;
#endif
    PERIPH_RCC_ATOMIC()
    {
        spi_ll_set_clk_source(pHw->hal.hw, clkSrc);
    }

    const spi_hal_timing_param_t timingParam = {
        .clk_src_hz     = srcHz,
        .half_duplex    = 0U,
        .no_compensate  = 1U,
        .expected_freq  = pCfg->maxHz,
        .duty_cycle     = 128U,
        .input_delay_ns = 0U,
        .use_gpio       = (busFlags & SPICOMMON_BUSFLAG_IOMUX_PINS) == 0U,
    };
    spi_hal_timing_conf_t timingConf;
    memset(&timingConf, 0, sizeof(timingConf));
    if (spi_hal_cal_clock_conf(&timingParam, &timingConf) != ESP_OK)
    {
        return false;
    }
    timingConf.clock_source    = clkSrc;
    timingConf.source_pre_div  = srcDiv;
    timingConf.rx_sample_point = SPI_SAMPLING_POINT_PHASE_0;

    pHw->devCfg.mode          = (int)pCfg->mode;
    pHw->devCfg.cs_setup      = 0;
    pHw->devCfg.cs_hold       = 0;
    pHw->devCfg.cs_pin_id     = 3; // No hardware CS; caller drives GPIO CS
    pHw->devCfg.timing_conf   = timingConf;
    pHw->devCfg.half_duplex   = 0U;
    pHw->devCfg.no_compensate = 1U;

    spi_hal_setup_device(&pHw->hal, &pHw->devCfg);
    spi_ll_disable_int(pHw->hal.hw);
    spi_ll_clear_int_stat(pHw->hal.hw);

    if (pCfg->bDma)
    {
        if (esp_intr_alloc(
                spicommon_irqsource_for_host(host), s_intrFlags(pCfg->irqPrio),
                s_spiIsr, pObj, &pSlot->intr
            ) != ESP_OK)
        {
            return false;
        }
        pHw->intr = pSlot->intr;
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
    embrHalSpiIrqHandler(pObj);
}

void
embrHalSpiDmaRxIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    embrHalSpiIrqHandler(pObj);
}

void
embrHalSpiIrqHandler
(
    embrHalSpiObj_t *pObj
)
{
    if (pObj == NULL || pObj->iface.pCtx == NULL)
    {
        return;
    }
    espIdfSpi_t *pHw = (espIdfSpi_t *)pObj->iface.pCtx;
    if (pHw->hal.hw == NULL)
    {
        return;
    }

    embrHalSpiAsyncInterrupt(&pHw->async);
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
s_spiIsr
(
    void *pArg
)
{
    embrHalSpiIrqHandler((embrHalSpiObj_t *)pArg);
}

/**
 * @brief Drops what the cache has of the buffer, before the DMA writes to it and after.
 *        Only whole lines: s_isCacheAligned().
 */
static void
s_syncRxCache
(
    uint8_t *pRx,
    uint32_t len
)
{
#if SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
    (void)esp_cache_msync(pRx, (size_t)len, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
#else
    (void)pRx;
    (void)len;
#endif
}

/**
 * @brief True if the DMA may write there: with a cache in front of the RAM, the buffer
 *        must not share a line with anything else.
 */
static bool
s_isCacheAligned
(
    const uint8_t *pRx,
    uint32_t       len
)
{
#if SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
    return (((uintptr_t)pRx | len) % EMBR_HAL_DMA_ALIGN) == 0U;
#else
    (void)pRx;
    (void)len;
    return true;
#endif
}

/** @brief Chains TX DMA descriptors repeatedly reading `s_dummyTxBuf` (0xFF). */
static void
s_setupDummyTxLink
(
    spi_dma_desc_t *pDesc,
    uint32_t        len
)
{
    pDesc        = ADDR_DMA_2_CPU(pDesc);
    uint32_t rem = len;
    uint32_t idx = 0U;
    while (rem > 0U)
    {
        const uint32_t chunk =
            (rem > ESPIDF_SPI_DUMMY_TX_BYTES) ? ESPIDF_SPI_DUMMY_TX_BYTES : rem;
        rem                    -= chunk;
        pDesc[idx].dw0.size     = chunk;
        pDesc[idx].dw0.length   = chunk;
        pDesc[idx].dw0.err_eof  = 0U;
        pDesc[idx].dw0.suc_eof  = (rem == 0U) ? 1U : 0U;
        pDesc[idx].dw0.owner    = DMA_DESCRIPTOR_BUFFER_OWNER_DMA;
        pDesc[idx].buffer       = s_dummyTxBuf;
        pDesc[idx].next = (rem == 0U) ? NULL : ADDR_CPU_2_DMA(&pDesc[idx + 1U]);
        ++idx;
    }
}

static bool
s_armDmaChunk
(
    void                    *pCtx,
    const embrHalSpiChunk_t *pChunk
)
{
    espIdfSpi_t   *pHw  = (espIdfSpi_t *)pCtx;
    spi_dev_t     *pDev = pHw->hal.hw;
    spi_dma_ctx_t *pDma = pHw->pDmaCtx;

    spi_ll_disable_int(pDev);
    spi_ll_clear_int_stat(pDev);
    spi_ll_dma_tx_enable(pDev, false);
    spi_ll_dma_rx_enable(pDev, false);

    spi_hal_trans_config_t trans;
    memset(&trans, 0, sizeof(trans));
    trans.tx_bitlen = (int)(pChunk->len * 8U);
    trans.rx_bitlen = (pChunk->pRx != NULL) ? (int)(pChunk->len * 8U) : 0;
    trans.line_mode.data_lines = 1U;
    trans.line_mode.addr_lines = 1U;
    trans.line_mode.cmd_lines  = 1U;
    trans.cs_keep_active       = 0;

    pHw->devCfg.half_duplex = (pChunk->pRx == NULL) ? 1U : 0U;
    spi_hal_setup_device(&pHw->hal, &pHw->devCfg);
    spi_hal_setup_trans(&pHw->hal, &pHw->devCfg, &trans);
    spi_hal_enable_data_line(pDev, true, pChunk->pRx != NULL);

    if (pChunk->pTx != NULL)
    {
#if SOC_CACHE_INTERNAL_MEM_VIA_L1CACHE
        (void)esp_cache_msync(
            (void *)(uintptr_t)pChunk->pTx, (size_t)pChunk->len,
            ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED
        );
#endif
        spicommon_dma_desc_setup_link(
            pDma->dmadesc_tx, pChunk->pTx, (int)pChunk->len, false
        );
    }
    else
    {
        s_setupDummyTxLink(pDma->dmadesc_tx, pChunk->len);
    }

    (void)gdma_reset(pDma->tx_dma_chan);
    spi_hal_hw_prepare_tx(pDev);
    (void)gdma_start(pDma->tx_dma_chan, (intptr_t)pDma->dmadesc_tx);

    if (pChunk->pRx != NULL)
    {
        s_syncRxCache(pChunk->pRx, pChunk->len);
        pHw->pActiveRx   = pChunk->pRx;
        pHw->activeRxLen = pChunk->len;
        spicommon_dma_desc_setup_link(
            pDma->dmadesc_rx, pChunk->pRx, (int)pChunk->len, true
        );
        (void)gdma_reset(pDma->rx_dma_chan);
        spi_hal_hw_prepare_rx(pDev);
        (void)gdma_start(pDma->rx_dma_chan, (intptr_t)pDma->dmadesc_rx);
    }
    else
    {
        pHw->pActiveRx   = NULL;
        pHw->activeRxLen = 0U;
    }

    spi_ll_enable_int(pDev);
    spi_hal_user_start(&pHw->hal);
    return true;
}

static void
s_hwStop
(
    void *pCtx
)
{
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (!pHw->bHasDma || pHw->pDmaCtx == NULL)
    {
        return;
    }
    spi_dev_t *pDev = pHw->hal.hw;
    spi_ll_disable_int(pDev);
    spi_ll_dma_tx_enable(pDev, false);
    spi_ll_dma_rx_enable(pDev, false);
    (void)gdma_stop(pHw->pDmaCtx->tx_dma_chan);
    (void)gdma_stop(pHw->pDmaCtx->rx_dma_chan);
    (void)gdma_reset(pHw->pDmaCtx->tx_dma_chan);
    (void)gdma_reset(pHw->pDmaCtx->rx_dma_chan);
    spi_ll_dma_tx_fifo_reset(pDev);
    spi_ll_dma_rx_fifo_reset(pDev);
    spi_ll_clear_int_stat(pDev);
    pHw->pActiveRx   = NULL;
    pHw->activeRxLen = 0U;
}

static bool
s_takeDone
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (!spi_ll_usr_is_done(pHw->hal.hw))
    {
        return false;
    }
    spi_ll_clear_int_stat(pHw->hal.hw);
    spi_ll_disable_int(pHw->hal.hw);
    if (pHw->pActiveRx != NULL)
    {
        s_syncRxCache(pHw->pActiveRx, pHw->activeRxLen);
        pHw->pActiveRx   = NULL;
        pHw->activeRxLen = 0U;
    }
    *pStatus = EMBR_HAL_OK;
    return true;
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
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (pHw == NULL || pHw->hal.hw == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!embrHalSpiAsyncBeginBlocking(&pHw->async))
    {
        return EMBR_HAL_BUSY;
    }

    spi_dev_t    *pDev    = pHw->hal.hw;
    const int64_t startUs = esp_timer_get_time();
    spi_ll_disable_int(pDev);
    spi_ll_dma_tx_enable(pDev, false);
    spi_ll_dma_rx_enable(pDev, false);
    spi_hal_setup_device(&pHw->hal, &pHw->devCfg);

    embrHalStatus_t status = EMBR_HAL_OK;
    uint32_t        sent   = 0U;
    while (sent < len)
    {
        uint32_t chunk = len - sent;
        if (chunk > (uint32_t)SOC_SPI_MAXIMUM_BUFFER_SIZE)
        {
            chunk = (uint32_t)SOC_SPI_MAXIMUM_BUFFER_SIZE;
        }

        uint8_t txTmp[SOC_SPI_MAXIMUM_BUFFER_SIZE];
        if (pTx != NULL)
        {
            memcpy(txTmp, &pTx[sent], chunk);
        }
        else
        {
            memset(txTmp, 0xFF, chunk);
        }

        spi_hal_trans_config_t trans;
        memset(&trans, 0, sizeof(trans));
        trans.tx_bitlen            = (int)(chunk * 8U);
        trans.rx_bitlen            = (pRx != NULL) ? (int)(chunk * 8U) : 0;
        trans.send_buffer          = txTmp;
        trans.rcv_buffer           = (pRx != NULL) ? &pRx[sent] : NULL;
        trans.line_mode.data_lines = 1U;
        trans.line_mode.addr_lines = 1U;
        trans.line_mode.cmd_lines  = 1U;

        pHw->devCfg.half_duplex = (pRx == NULL) ? 1U : 0U;
        spi_hal_setup_device(&pHw->hal, &pHw->devCfg);
        spi_hal_setup_trans(&pHw->hal, &pHw->devCfg, &trans);
        spi_hal_enable_data_line(pDev, true, pRx != NULL);
        spi_hal_push_tx_buffer(&pHw->hal, &trans);
        spi_hal_user_start(&pHw->hal);

        while (!spi_hal_usr_is_done(&pHw->hal))
        {
            if (timeoutMs != EMBR_HAL_WAIT_FOREVER &&
                (esp_timer_get_time() - startUs) >=
                    ((int64_t)timeoutMs * 1000LL))
            {
                status = EMBR_HAL_TIMEOUT;
                break;
            }
        }
        if (status != EMBR_HAL_OK)
        {
            break;
        }
        if (pRx != NULL)
        {
            spi_hal_fetch_result(&pHw->hal);
        }
        spi_ll_clear_int_stat(pDev);
        sent += chunk;
    }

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
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (pHw == NULL || pHw->hal.hw == NULL || len == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (!pHw->bHasDma || pHw->pDmaCtx == NULL)
    {
        return EMBR_HAL_UNSUPPORTED;
    }
    if (pRx != NULL && !s_isCacheAligned(pRx, len))
    {
        return EMBR_HAL_INVALID;
    }

    const uint32_t maxChunk =
        (pTx != NULL) ? pHw->maxChunk : ESPIDF_SPI_MAX_NULL_TX_CHUNK;
    const embrHalSpiChunk_t all = {.pTx = pTx, .pRx = pRx, .len = len};
    return embrHalSpiAsyncStart(&pHw->async, &all, maxChunk, false);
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
    if (pHw == NULL || !pHw->bHasDma || pHw->pDmaCtx == NULL ||
        pHw->hal.hw == NULL || pData == NULL || len == 0U)
    {
        return false;
    }
    const embrHalSpiChunk_t all = {.pTx = pData, .pRx = NULL, .len = len};
    return embrHalSpiAsyncStart(&pHw->async, &all, pHw->maxChunk, true) ==
           EMBR_HAL_OK;
}

static void
s_spiCancel
(
    void *pCtx
)
{
    espIdfSpi_t *pHw = (espIdfSpi_t *)pCtx;
    if (pHw == NULL || pHw->hal.hw == NULL)
    {
        return;
    }
    embrHalSpiAsyncCancel(&pHw->async);
}
