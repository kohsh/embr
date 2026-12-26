/**
 * @file stm32_spi.c
 * @brief STM32 full-duplex SPI master + DMA HAL implementation (opaque handle,
 *        zero globals, shared by STM32F4 and STM32G4).
 */

/* ==== Application Includes ================================================ */
#include "../irq/chip.h"
#include "../irq/spi_async.h"
#include "stm32_dma.h"
#include "stm32_pin.h"
#include "stm32_spi_family.h"

#include <embr/hal/spi.h>
#include <embr/hal/timing.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Constants =========================================================== */

#define STM32_SPI_MAX_DMA_CHUNK (65535U)
#define STM32_SPI_BUSY_SPIN_MAX (100000U)

/* ==== Internal Types ====================================================== */

typedef struct stm32Spi
{
    /** Must remain first member for container recovery in HAL callbacks. */
    SPI_HandleTypeDef hspi;
    DMA_HandleTypeDef hdmaTx;
    DMA_HandleTypeDef hdmaRx;
    embrHalSpiAsync_t async;
    bool            bChunkDone; /**< From the DMA callbacks to s_takeDone(). */
    embrHalStatus_t chunkStatus;
    bool            bHasTxDma;
    bool            bHasRxDma;
    uint8_t         dummyRx;
} stm32Spi_t;

/** @brief One of the chip's SPIs, and what it hangs on. */
typedef struct stm32SpiPort
{
    embrHalSpiId_t     id;
    SPI_TypeDef       *pInstance;
    volatile uint32_t *pClockEnable; /**< The RCC register that turns it on. */
    uint32_t           clockMask;    /**< Its bit there. */
    bool               bApb2;        /**< On APB2, else on APB1. */
    IRQn_Type          irqn;         /**< SPI peripheral interrupt. */
    uint32_t           txRequest;    /**< DMA request/channel to send. */
    uint32_t           rxRequest;    /**< DMA request/channel to receive. */
} stm32SpiPort_t;

_Static_assert(
    offsetof(stm32Spi_t, hspi) == 0U,
    "stm32Spi_t.hspi must be the first struct member"
);
_Static_assert(
    sizeof(stm32Spi_t) <= EMBR_HAL_SPI_STORAGE_SIZE,
    "EMBR_HAL_SPI_STORAGE_SIZE is too small"
);
_Static_assert(
    _Alignof(stm32Spi_t) <= 8U,
    "stm32Spi_t alignment exceeds storage alignment"
);
_Static_assert(
    (offsetof(embrHalSpiObj_t, storage) % 8U) == 0U,
    "embrHalSpiObj_t.storage must be 8-byte aligned"
);

/* ==== Forward Declarations ================================================ */

static const stm32SpiPort_t *s_findSpi(embrHalSpiId_t id);
static bool s_mapPrescaler(uint32_t divider, uint32_t *pPrescaler);
static bool s_timedOut(uint32_t startMs, uint32_t timeoutMs);
static void s_drainRx(stm32Spi_t *pHw);
static void s_waitNotBusy(SPI_TypeDef *pSpi);
static bool s_armDmaChunk(void *pCtx, const embrHalSpiChunk_t *pChunk);
static void s_hwStop(void *pCtx);
static bool s_takeDone(void *pCtx, embrHalStatus_t *pStatus);
static void s_onChunkDone(stm32Spi_t *pHw, embrHalStatus_t status);
static void s_dmaRxCpltCb(DMA_HandleTypeDef *pHdma);
static void s_dmaTxCpltCb(DMA_HandleTypeDef *pHdma);
static void s_dmaErrCb(DMA_HandleTypeDef *pHdma);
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

static const stm32SpiPort_t kSpis[] = {EMBR_HAL_STM32_SPI_PORTS};

/** @brief Constant 0xFF byte sourced by TX DMA when pTx is NULL. */
static const uint8_t kDummyTx = 0xFFU;

static const embrHalSpiAsyncPort_t kAsyncPort = {
    .pIrq     = &embrHalChipIrqPort,
    .arm      = s_armDmaChunk,
    .takeDone = s_takeDone,
    .stop     = s_hwStop,
};

static const embrHalSpiOps_t stm32SpiOps = {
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
    if (pObj == NULL || pCfg == NULL || pCfg->mode > EMBR_HAL_SPI_MODE_3)
    {
        return false;
    }

    const stm32SpiPort_t *pPort = s_findSpi(pCfg->spi);
    if (pPort == NULL)
    {
        return false;
    }
    const uint32_t busHz =
        pPort->bApb2 ? HAL_RCC_GetPCLK2Freq() : HAL_RCC_GetPCLK1Freq();
    uint32_t prescaler = 0U;
    if (!s_mapPrescaler(embrHalDividerFor(busHz, pCfg->maxHz), &prescaler))
    {
        return false;
    }

    stm32Spi_t *pHw = (stm32Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    embrHalSpiAsyncInit(&pHw->async, &kAsyncPort, pHw, pCfg);

    SET_BIT(*pPort->pClockEnable, pPort->clockMask);
    (void)READ_BIT(*pPort->pClockEnable, pPort->clockMask);

    if (!embrHalStm32PinRoute(
            pCfg->pinSck, EMBR_HAL_GPIO_PULL_NONE, EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ) ||
        !embrHalStm32PinRoute(
            pCfg->pinMosi, EMBR_HAL_GPIO_PULL_NONE,
            EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }
    if (embrHalPinIsWired(pCfg->pinMiso) &&
        !embrHalStm32PinRoute(
            pCfg->pinMiso, EMBR_HAL_GPIO_PULL_NONE,
            EMBR_HAL_GPIO_SPEED_VERY_HIGH
        ))
    {
        return false;
    }

    if (pCfg->bDma)
    {
        const embrHalStm32SpiDma_t *pDma =
            (const embrHalStm32SpiDma_t *)pCfg->pBackend;
        if (pDma == NULL || !embrHalStm32DmaOpen(
                                &pHw->hdmaTx, &pDma->tx, pPort->txRequest,
                                DMA_MEMORY_TO_PERIPH, pCfg->irqPrio
                            ))
        {
            return false;
        }
        __HAL_LINKDMA(&pHw->hspi, hdmatx, pHw->hdmaTx);
        pHw->bHasTxDma = true;

        if (pDma->rx.controller != 0U)
        {
            if (!embrHalStm32DmaOpen(
                    &pHw->hdmaRx, &pDma->rx, pPort->rxRequest,
                    DMA_PERIPH_TO_MEMORY, pCfg->irqPrio
                ))
            {
                return false;
            }
            __HAL_LINKDMA(&pHw->hspi, hdmarx, pHw->hdmaRx);
            pHw->bHasRxDma = true;
        }
    }

    // Disable SPI before reconfiguring CR1 (RM0383 20.3.3 / RM0440 40.4.9).
    CLEAR_BIT(pPort->pInstance->CR1, SPI_CR1_SPE);
    CLEAR_BIT(pPort->pInstance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);

    pHw->hspi.Instance         = pPort->pInstance;
    pHw->hspi.Init.Mode        = SPI_MODE_MASTER;
    pHw->hspi.Init.Direction   = SPI_DIRECTION_2LINES;
    pHw->hspi.Init.DataSize    = SPI_DATASIZE_8BIT;
    pHw->hspi.Init.CLKPolarity = (pCfg->mode >= EMBR_HAL_SPI_MODE_2)
                                     ? SPI_POLARITY_HIGH
                                     : SPI_POLARITY_LOW;
    pHw->hspi.Init.CLKPhase =
        (((uint32_t)pCfg->mode & 1U) != 0U) ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    pHw->hspi.Init.NSS               = SPI_NSS_SOFT;
    pHw->hspi.Init.BaudRatePrescaler = prescaler;
    pHw->hspi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    pHw->hspi.Init.TIMode            = SPI_TIMODE_DISABLE;
    pHw->hspi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    pHw->hspi.Init.CRCPolynomial     = 7U;

    EMBR_HAL_STM32_SPI_INIT_MORE(&pHw->hspi.Init);
    if (HAL_SPI_Init(&pHw->hspi) != HAL_OK)
    {
        return false;
    }

    pObj->iface.pOps = &stm32SpiOps;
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
    stm32Spi_t *pHw = (stm32Spi_t *)pObj->iface.pCtx;
    if (pHw->bHasTxDma)
    {
        HAL_DMA_IRQHandler(&pHw->hdmaTx);
    }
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
    stm32Spi_t *pHw = (stm32Spi_t *)pObj->iface.pCtx;
    if (pHw->bHasRxDma)
    {
        HAL_DMA_IRQHandler(&pHw->hdmaRx);
    }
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
    stm32Spi_t *pHw = (stm32Spi_t *)pObj->iface.pCtx;
    if (pHw->hspi.Instance != NULL)
    {
        HAL_SPI_IRQHandler(&pHw->hspi);
    }
}

/* ==== Static Function Implementations ===================================== */

static const stm32SpiPort_t *
s_findSpi
(
    embrHalSpiId_t id
)
{
    for (size_t i = 0U; i < (sizeof kSpis / sizeof kSpis[0]); ++i)
    {
        if (kSpis[i].id == id)
        {
            return &kSpis[i];
        }
    }
    return NULL;
}

/**
 * @brief The register value for the smallest divider the SPI has, 2 to 256 in
 *        powers of two, that is at least @p divider.
 */
static bool
s_mapPrescaler
(
    uint32_t  divider,
    uint32_t *pPrescaler
)
{
    static const uint32_t kPrescalers[] = {
        SPI_BAUDRATEPRESCALER_2,   SPI_BAUDRATEPRESCALER_4,
        SPI_BAUDRATEPRESCALER_8,   SPI_BAUDRATEPRESCALER_16,
        SPI_BAUDRATEPRESCALER_32,  SPI_BAUDRATEPRESCALER_64,
        SPI_BAUDRATEPRESCALER_128, SPI_BAUDRATEPRESCALER_256,
    };
    if (divider == 0U)
    {
        return false;
    }
    for (size_t i = 0U; i < (sizeof kPrescalers / sizeof kPrescalers[0]); ++i)
    {
        if ((2UL << i) >= divider)
        {
            *pPrescaler = kPrescalers[i];
            return true;
        }
    }
    return false;
}

static bool
s_timedOut
(
    uint32_t startMs,
    uint32_t timeoutMs
)
{
    return timeoutMs != HAL_MAX_DELAY && (HAL_GetTick() - startMs) >= timeoutMs;
}

static void
s_drainRx
(
    stm32Spi_t *pHw
)
{
    SPI_TypeDef *pSpi = pHw->hspi.Instance;
    while ((pSpi->SR & SPI_SR_RXNE) != 0U)
    {
        (void)*(__I uint8_t *)&pSpi->DR;
    }
    __HAL_SPI_CLEAR_OVRFLAG(&pHw->hspi);
}

static void
s_waitNotBusy
(
    SPI_TypeDef *pSpi
)
{
    for (uint32_t i = 0U; i < STM32_SPI_BUSY_SPIN_MAX &&
                          (pSpi->SR & EMBR_HAL_STM32_SPI_BUSY) != 0U;
         ++i)
    {
    }
}

static bool
s_armDmaChunk
(
    void                    *pCtx,
    const embrHalSpiChunk_t *pChunk
)
{
    stm32Spi_t  *pHw  = (stm32Spi_t *)pCtx;
    SPI_TypeDef *pSpi = pHw->hspi.Instance;
    CLEAR_BIT(pSpi->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
    s_drainRx(pHw);
    SET_BIT(pSpi->CR1, SPI_CR1_SPE);

    const uint32_t txAddr = (pChunk->pTx != NULL)
                                ? (uint32_t)(uintptr_t)pChunk->pTx
                                : (uint32_t)(uintptr_t)&kDummyTx;
    embrHalStm32DmaSetMemInc(&pHw->hdmaTx, pChunk->pTx != NULL);

    if (pHw->bHasRxDma)
    {
        const uint32_t rxAddr = (pChunk->pRx != NULL)
                                    ? (uint32_t)(uintptr_t)pChunk->pRx
                                    : (uint32_t)(uintptr_t)&pHw->dummyRx;
        embrHalStm32DmaSetMemInc(&pHw->hdmaRx, pChunk->pRx != NULL);

        pHw->hdmaRx.XferCpltCallback  = s_dmaRxCpltCb;
        pHw->hdmaRx.XferErrorCallback = s_dmaErrCb;
        pHw->hdmaTx.XferCpltCallback  = NULL;
        pHw->hdmaTx.XferErrorCallback = s_dmaErrCb;

        if (HAL_DMA_Start_IT(
                &pHw->hdmaRx, (uint32_t)(uintptr_t)&pSpi->DR, rxAddr,
                pChunk->len
            ) != HAL_OK)
        {
            return false;
        }
        if (HAL_DMA_Start(
                &pHw->hdmaTx, txAddr, (uint32_t)(uintptr_t)&pSpi->DR,
                pChunk->len
            ) != HAL_OK)
        {
            (void)HAL_DMA_Abort(&pHw->hdmaRx);
            return false;
        }
        SET_BIT(pSpi->CR2, SPI_CR2_RXDMAEN | SPI_CR2_TXDMAEN);
        return true;
    }

    // TX-only DMA (no RX stream configured, e.g. legacy ST7789 display bus).
    pHw->hdmaTx.XferCpltCallback  = s_dmaTxCpltCb;
    pHw->hdmaTx.XferErrorCallback = s_dmaErrCb;
    if (HAL_DMA_Start_IT(
            &pHw->hdmaTx, txAddr, (uint32_t)(uintptr_t)&pSpi->DR, pChunk->len
        ) != HAL_OK)
    {
        return false;
    }
    SET_BIT(pSpi->CR2, SPI_CR2_TXDMAEN);
    return true;
}

static void
s_hwStop
(
    void *pCtx
)
{
    stm32Spi_t  *pHw  = (stm32Spi_t *)pCtx;
    SPI_TypeDef *pSpi = pHw->hspi.Instance;
    CLEAR_BIT(pSpi->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
    pHw->bChunkDone = false;
    if (pHw->bHasTxDma)
    {
        (void)HAL_DMA_Abort(&pHw->hdmaTx);
    }
    if (pHw->bHasRxDma)
    {
        (void)HAL_DMA_Abort(&pHw->hdmaRx);
    }
    s_waitNotBusy(pSpi);
    s_drainRx(pHw);
}

/** @brief The DMA's interrupt says that the chunk is over. */
static void
s_onChunkDone
(
    stm32Spi_t     *pHw,
    embrHalStatus_t status
)
{
    pHw->bChunkDone  = true;
    pHw->chunkStatus = status;
    embrHalSpiAsyncInterrupt(&pHw->async);
}

static bool
s_takeDone
(
    void            *pCtx,
    embrHalStatus_t *pStatus
)
{
    stm32Spi_t *pHw   = (stm32Spi_t *)pCtx;
    const bool  bDone = pHw->bChunkDone;
    pHw->bChunkDone   = false;
    *pStatus          = pHw->chunkStatus;
    return bDone;
}

static void
s_dmaRxCpltCb
(
    DMA_HandleTypeDef *pHdma
)
{
    if (pHdma == NULL || pHdma->Parent == NULL)
    {
        return;
    }
    stm32Spi_t  *pHw  = (stm32Spi_t *)pHdma->Parent;
    SPI_TypeDef *pSpi = pHw->hspi.Instance;
    CLEAR_BIT(pSpi->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN);
    (void)HAL_DMA_Abort(&pHw->hdmaTx);
    s_waitNotBusy(pSpi);
    s_onChunkDone(pHw, EMBR_HAL_OK);
}

static void
s_dmaTxCpltCb
(
    DMA_HandleTypeDef *pHdma
)
{
    if (pHdma == NULL || pHdma->Parent == NULL)
    {
        return;
    }
    stm32Spi_t  *pHw  = (stm32Spi_t *)pHdma->Parent;
    SPI_TypeDef *pSpi = pHw->hspi.Instance;
    CLEAR_BIT(pSpi->CR2, SPI_CR2_TXDMAEN);
    s_waitNotBusy(pSpi);
    s_drainRx(pHw);
    s_onChunkDone(pHw, EMBR_HAL_OK);
}

static void
s_dmaErrCb
(
    DMA_HandleTypeDef *pHdma
)
{
    if (pHdma == NULL || pHdma->Parent == NULL)
    {
        return;
    }
    stm32Spi_t *pHw = (stm32Spi_t *)pHdma->Parent;
    s_hwStop(pHw);
    s_onChunkDone(pHw, EMBR_HAL_ERROR);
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
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL)
    {
        return EMBR_HAL_INVALID;
    }
    if (!embrHalSpiAsyncBeginBlocking(&pHw->async))
    {
        return EMBR_HAL_BUSY;
    }

    SPI_TypeDef   *pSpi    = pHw->hspi.Instance;
    const uint32_t startMs = HAL_GetTick();
    s_drainRx(pHw);
    SET_BIT(pSpi->CR1, SPI_CR1_SPE);

    embrHalStatus_t status = EMBR_HAL_OK;
    for (uint32_t i = 0U; i < len; ++i)
    {
        while ((pSpi->SR & SPI_SR_TXE) == 0U)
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
        *(__IO uint8_t *)&pSpi->DR = (pTx != NULL) ? pTx[i] : 0xFFU;
        while ((pSpi->SR & SPI_SR_RXNE) == 0U)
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
        const uint8_t byte = *(__I uint8_t *)&pSpi->DR;
        if (pRx != NULL)
        {
            pRx[i] = byte;
        }
    }

    if (status == EMBR_HAL_OK)
    {
        while ((pSpi->SR & SPI_SR_TXE) == 0U ||
               (pSpi->SR & EMBR_HAL_STM32_SPI_BUSY) != 0U)
        {
            if (s_timedOut(startMs, timeoutMs))
            {
                status = EMBR_HAL_TIMEOUT;
                break;
            }
        }
    }

    s_drainRx(pHw);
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
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL || len == 0U)
    {
        return EMBR_HAL_INVALID;
    }
    if (!pHw->bHasTxDma || (pRx != NULL && !pHw->bHasRxDma))
    {
        return EMBR_HAL_UNSUPPORTED;
    }

    const embrHalSpiChunk_t all = {.pTx = pTx, .pRx = pRx, .len = len};
    return embrHalSpiAsyncStart(
        &pHw->async, &all, STM32_SPI_MAX_DMA_CHUNK, false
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
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || !pHw->bHasTxDma || pHw->hspi.Instance == NULL ||
        pData == NULL || len == 0U)
    {
        return false;
    }
    const embrHalSpiChunk_t all = {.pTx = pData, .pRx = NULL, .len = len};
    return embrHalSpiAsyncStart(
               &pHw->async, &all, STM32_SPI_MAX_DMA_CHUNK, true
           ) == EMBR_HAL_OK;
}

static void
s_spiCancel
(
    void *pCtx
)
{
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL)
    {
        return;
    }
    embrHalSpiAsyncCancel(&pHw->async);
}
