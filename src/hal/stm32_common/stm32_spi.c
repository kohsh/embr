/**
 * @file stm32_spi.c
 * @brief STM32 SPI master + DMAMUX1 TX DMA HAL implementation (opaque
 *        handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include "stm32_dma.h"
#include "stm32_pin.h"

#include <embr/hal/spi.h>
#include <embr/hal/timing.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Types ====================================================== */

typedef struct stm32Spi
{
    /** Must remain first member for container recovery in HAL callback. */
    SPI_HandleTypeDef    hspi;
    DMA_HandleTypeDef    hdmaTx;
    bool                 bHasDma;
    embrHalSpiTxCpltFn_t txCpltCb;
    void                *pTxCpltCtx;
} stm32Spi_t;

/** @brief One of the chip's SPIs, and what it hangs on. */
typedef struct stm32SpiPort
{
    embrHalSpiId_t     id;
    SPI_TypeDef       *pInstance;
    volatile uint32_t *pClockEnable; /**< The RCC register that turns it on. */
    uint32_t           clockMask;    /**< Its bit there. */
    bool               bApb2;        /**< On APB2, else on APB1. */
    uint32_t           txRequest;    /**< Its DMA request to send. */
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
static bool s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);
static void s_spiTxCpltCb(SPI_HandleTypeDef *pHspi);

/* ==== Static Constants ==================================================== */

static const stm32SpiPort_t kSpis[] = {EMBR_HAL_STM32_SPIS};

static const embrHalSpiOps_t stm32SpiOps = {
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
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;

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
        pHw->bHasDma = true;
    }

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

    if (HAL_SPI_RegisterCallback(
            &pHw->hspi, HAL_SPI_TX_COMPLETE_CB_ID, s_spiTxCpltCb
        ) != HAL_OK)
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
    if (pHw->bHasDma)
    {
        HAL_DMA_IRQHandler(&pHw->hdmaTx);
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

static void
s_spiTxCpltCb
(
    SPI_HandleTypeDef *pHspi
)
{
    if (pHspi == NULL)
    {
        return;
    }
    stm32Spi_t *pHw = (stm32Spi_t *)pHspi;
    if (pHw->txCpltCb != NULL)
    {
        pHw->txCpltCb(pHw->pTxCpltCtx);
    }
}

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
    return false; // Even the slowest is too fast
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

static bool
s_spiTransmit
(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
)
{
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL || pData == NULL ||
        len == 0U || HAL_SPI_GetState(&pHw->hspi) != HAL_SPI_STATE_READY)
    {
        return false;
    }

    SPI_TypeDef   *pSpi    = pHw->hspi.Instance;
    const uint32_t startMs = HAL_GetTick();
    SET_BIT(pSpi->CR1, SPI_CR1_SPE);
    for (uint16_t i = 0U; i < len; ++i)
    {
        while ((pSpi->SR & SPI_SR_TXE) == 0U)
        {
            if (s_timedOut(startMs, timeoutMs))
            {
                return false;
            }
        }
        *(__IO uint8_t *)&pSpi->DR = pData[i];
    }
    while ((pSpi->SR & SPI_SR_TXE) == 0U ||
           (pSpi->SR & EMBR_HAL_STM32_SPI_BUSY) != 0U)
    {
        if (s_timedOut(startMs, timeoutMs))
        {
            return false;
        }
    }

    // Each byte sent also received one, which nobody wants.
    while ((pSpi->SR & SPI_SR_RXNE) != 0U)
    {
        (void)*(__I uint8_t *)&pSpi->DR;
    }
    __HAL_SPI_CLEAR_OVRFLAG(&pHw->hspi);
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
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || !pHw->bHasDma || pHw->hspi.Instance == NULL ||
        pData == NULL || len == 0U)
    {
        return false;
    }
    return HAL_SPI_Transmit_DMA(&pHw->hspi, (uint8_t *)(uintptr_t)pData, len) ==
           HAL_OK;
}
