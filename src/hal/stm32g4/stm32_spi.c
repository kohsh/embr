/**
 * @file stm32_spi.c
 * @brief STM32G4 SPI master + DMAMUX1 TX DMA HAL implementation (opaque
 *        handle, zero globals).
 */

/* ==== Application Includes ================================================ */
#include <embr/hal/spi.h>

/* ==== System Includes ===================================================== */
#include <stm32g4xx_hal.h>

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

static SPI_TypeDef         *s_mapSpi(embrHalSpiId_t id);
static void                 s_enableSpiClk(embrHalSpiId_t id);
static uint32_t             s_mapSpiPrescaler(embrHalSpiPrescaler_t prescaler);
static uint32_t             s_mapSpiTxDmaRequest(embrHalSpiId_t id);
static DMA_Channel_TypeDef *s_mapDmaChannel(uint8_t controller, uint8_t idx);
static IRQn_Type            s_mapDmaIrqn(uint8_t controller, uint8_t idx);
static void                 s_enableDmaClk(uint8_t controller);
static bool                 s_spiTransmit(
    void          *pCtx,
    const uint8_t *pData,
    uint16_t       len,
    uint32_t       timeoutMs
);
static bool s_spiTransmitDma(void *pCtx, const uint8_t *pData, uint16_t len);
static void s_spiTxCpltCb(SPI_HandleTypeDef *pHspi);

/* ==== Static Constants ==================================================== */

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

    SPI_TypeDef *pSpiInst = s_mapSpi(pCfg->spi);
    if (pSpiInst == NULL)
    {
        return false;
    }

    stm32Spi_t *pHw = (stm32Spi_t *)(void *)pObj->storage;
    memset(pHw, 0, sizeof(*pHw));
    pHw->txCpltCb   = pCfg->txCpltCb;
    pHw->pTxCpltCtx = pCfg->pTxCpltCtx;

    s_enableSpiClk(pCfg->spi);
    if (!embrHalGpioConfigureAf(&pCfg->pinSck) ||
        !embrHalGpioConfigureAf(&pCfg->pinMosi))
    {
        return false;
    }

    if (pCfg->dmaTx.bEnabled)
    {
        DMA_Channel_TypeDef *pDmaCh =
            s_mapDmaChannel(pCfg->dmaTx.controller, pCfg->dmaTx.stream);
        if (pDmaCh == NULL)
        {
            return false;
        }
        s_enableDmaClk(pCfg->dmaTx.controller);

        pHw->hdmaTx.Instance       = pDmaCh;
        pHw->hdmaTx.Init.Request   = (pCfg->dmaTx.channel != 0U)
                                         ? (uint32_t)pCfg->dmaTx.channel
                                         : s_mapSpiTxDmaRequest(pCfg->spi);
        pHw->hdmaTx.Init.Direction = DMA_MEMORY_TO_PERIPH;
        pHw->hdmaTx.Init.PeriphInc = DMA_PINC_DISABLE;
        pHw->hdmaTx.Init.MemInc    = DMA_MINC_ENABLE;
        pHw->hdmaTx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        pHw->hdmaTx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        pHw->hdmaTx.Init.Mode                = DMA_NORMAL;
        pHw->hdmaTx.Init.Priority            = DMA_PRIORITY_MEDIUM;

        if (HAL_DMA_Init(&pHw->hdmaTx) != HAL_OK)
        {
            return false;
        }
        __HAL_LINKDMA(&pHw->hspi, hdmatx, pHw->hdmaTx);

        IRQn_Type dmaIrq =
            s_mapDmaIrqn(pCfg->dmaTx.controller, pCfg->dmaTx.stream);
        HAL_NVIC_SetPriority(dmaIrq, pCfg->dmaTx.irqPrio, 0U);
        HAL_NVIC_EnableIRQ(dmaIrq);
        pHw->bHasDma = true;
    }

    pHw->hspi.Instance               = pSpiInst;
    pHw->hspi.Init.Mode              = SPI_MODE_MASTER;
    pHw->hspi.Init.Direction         = SPI_DIRECTION_2LINES;
    pHw->hspi.Init.DataSize          = SPI_DATASIZE_8BIT;
    pHw->hspi.Init.CLKPolarity       = SPI_POLARITY_LOW;
    pHw->hspi.Init.CLKPhase          = SPI_PHASE_1EDGE;
    pHw->hspi.Init.NSS               = SPI_NSS_SOFT;
    pHw->hspi.Init.BaudRatePrescaler = s_mapSpiPrescaler(pCfg->prescaler);
    pHw->hspi.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    pHw->hspi.Init.TIMode            = SPI_TIMODE_DISABLE;
    pHw->hspi.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    pHw->hspi.Init.CRCPolynomial     = 7U;
    pHw->hspi.Init.CRCLength         = SPI_CRC_LENGTH_DATASIZE;
    pHw->hspi.Init.NSSPMode          = SPI_NSS_PULSE_DISABLE;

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

static SPI_TypeDef *
s_mapSpi
(
    embrHalSpiId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_1: return SPI1;
        case EMBR_HAL_SPI_2: return SPI2;
        case EMBR_HAL_SPI_3: return SPI3;
        default: return NULL;
    }
}

static void
s_enableSpiClk
(
    embrHalSpiId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_1: __HAL_RCC_SPI1_CLK_ENABLE(); break;
        case EMBR_HAL_SPI_2: __HAL_RCC_SPI2_CLK_ENABLE(); break;
        case EMBR_HAL_SPI_3: __HAL_RCC_SPI3_CLK_ENABLE(); break;
        default: break;
    }
}

static uint32_t
s_mapSpiPrescaler
(
    embrHalSpiPrescaler_t prescaler
)
{
    switch (prescaler)
    {
        case EMBR_HAL_SPI_PRESCALER_2: return SPI_BAUDRATEPRESCALER_2;
        case EMBR_HAL_SPI_PRESCALER_4: return SPI_BAUDRATEPRESCALER_4;
        case EMBR_HAL_SPI_PRESCALER_8: return SPI_BAUDRATEPRESCALER_8;
        case EMBR_HAL_SPI_PRESCALER_16: return SPI_BAUDRATEPRESCALER_16;
        case EMBR_HAL_SPI_PRESCALER_32: return SPI_BAUDRATEPRESCALER_32;
        case EMBR_HAL_SPI_PRESCALER_64: return SPI_BAUDRATEPRESCALER_64;
        case EMBR_HAL_SPI_PRESCALER_128: return SPI_BAUDRATEPRESCALER_128;
        case EMBR_HAL_SPI_PRESCALER_256: return SPI_BAUDRATEPRESCALER_256;
        default: return SPI_BAUDRATEPRESCALER_8;
    }
}

static uint32_t
s_mapSpiTxDmaRequest
(
    embrHalSpiId_t id
)
{
    switch (id)
    {
        case EMBR_HAL_SPI_1: return DMA_REQUEST_SPI1_TX;
        case EMBR_HAL_SPI_2: return DMA_REQUEST_SPI2_TX;
        case EMBR_HAL_SPI_3: return DMA_REQUEST_SPI3_TX;
        default: return DMA_REQUEST_SPI1_TX;
    }
}

static DMA_Channel_TypeDef *
s_mapDmaChannel
(
    uint8_t controller,
    uint8_t idx
)
{
    static DMA_Channel_TypeDef *const pDma1Channels[8] = {
        DMA1_Channel1, DMA1_Channel2, DMA1_Channel3, DMA1_Channel4,
        DMA1_Channel5, DMA1_Channel6, DMA1_Channel7, DMA1_Channel8,
    };
    static DMA_Channel_TypeDef *const pDma2Channels[8] = {
        DMA2_Channel1, DMA2_Channel2, DMA2_Channel3, DMA2_Channel4,
        DMA2_Channel5, DMA2_Channel6, DMA2_Channel7, DMA2_Channel8,
    };
    if (idx >= 8U)
    {
        return NULL;
    }
    if (controller == 1U)
    {
        return pDma1Channels[idx];
    }
    if (controller == 2U)
    {
        return pDma2Channels[idx];
    }
    return NULL;
}

static IRQn_Type
s_mapDmaIrqn
(
    uint8_t controller,
    uint8_t idx
)
{
    static const IRQn_Type dma1Irq[8] = {
        DMA1_Channel1_IRQn, DMA1_Channel2_IRQn, DMA1_Channel3_IRQn,
        DMA1_Channel4_IRQn, DMA1_Channel5_IRQn, DMA1_Channel6_IRQn,
        DMA1_Channel7_IRQn, DMA1_Channel8_IRQn,
    };
    static const IRQn_Type dma2Irq[8] = {
        DMA2_Channel1_IRQn, DMA2_Channel2_IRQn, DMA2_Channel3_IRQn,
        DMA2_Channel4_IRQn, DMA2_Channel5_IRQn, DMA2_Channel6_IRQn,
        DMA2_Channel7_IRQn, DMA2_Channel8_IRQn,
    };
    if (idx >= 8U)
    {
        return DMA1_Channel1_IRQn;
    }
    return (controller == 1U) ? dma1Irq[idx] : dma2Irq[idx];
}

static void
s_enableDmaClk
(
    uint8_t controller
)
{
    __HAL_RCC_DMAMUX1_CLK_ENABLE();
    if (controller == 1U)
    {
        __HAL_RCC_DMA1_CLK_ENABLE();
    }
    else if (controller == 2U)
    {
        __HAL_RCC_DMA2_CLK_ENABLE();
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
    stm32Spi_t *pHw = (stm32Spi_t *)pCtx;
    if (pHw == NULL || pHw->hspi.Instance == NULL || pData == NULL || len == 0U)
    {
        return false;
    }

    SPI_TypeDef   *pSpi    = pHw->hspi.Instance;
    const uint32_t startMs = HAL_GetTick();

    if ((pSpi->CR1 & SPI_CR1_SPE) == 0U)
    {
        SET_BIT(pSpi->CR1, SPI_CR1_SPE);
    }

    /* Write 8-bit accesses to DR per RM0440 §39.5.8 rather than HAL's 16-bit
     * FIFO packing path, ensuring exact byte ordering on both STM32G4 silicon
     * and Renode's STM32SPI peripheral model. */
    for (uint16_t i = 0U; i < len; ++i)
    {
        while ((pSpi->SR & SPI_SR_TXE) == 0U)
        {
            if (timeoutMs != HAL_MAX_DELAY &&
                (HAL_GetTick() - startMs) >= timeoutMs)
            {
                return false;
            }
        }
        *(__IO uint8_t *)&pSpi->DR = pData[i];
    }

    while ((pSpi->SR & (SPI_SR_FTLVL | SPI_SR_BSY)) != 0U)
    {
        if (timeoutMs != HAL_MAX_DELAY &&
            (HAL_GetTick() - startMs) >= timeoutMs)
        {
            return false;
        }
    }

    /* Clear overrun and drain RX FIFO from full-duplex dummy clocks. */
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
