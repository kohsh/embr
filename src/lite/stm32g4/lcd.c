/**
 * @file lcd.c
 * @ingroup embr_lite_stm32g4
 * @brief The ST7789 on SPI (RM0440 §39) with a DMA + DMAMUX1 channel for
 *        pixels (RM0440 §11-12), configured from #embrLiteLcd_t.
 */

/* ==== Application Includes ================================================ */
#include <embr/lite/stm32g4/clock.h>
#include <embr/lite/stm32g4/lcd.h>
#include <embr/lite/stm32g4/pin.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Macros ====================================================== */

#define LCD_CMD_SWRESET 0x01U
#define LCD_CMD_SLPOUT  0x11U
#define LCD_CMD_NORON   0x13U
#define LCD_CMD_INVON   0x21U
#define LCD_CMD_DISPON  0x29U
#define LCD_CMD_CASET   0x2AU
#define LCD_CMD_RASET   0x2BU
#define LCD_CMD_RAMWR   0x2CU
#define LCD_CMD_MADCTL  0x36U
#define LCD_CMD_COLMOD  0x3AU

/** @brief COLMOD: 16 bits per pixel. */
#define LCD_COLMOD_RGB565 0x55U

/** @brief Offset and stride of DMA channels in DMA1/DMA2. */
#define LCD_DMA_CH_FIRST 0x08UL
#define LCD_DMA_CH_SIZE  0x14UL

/** @brief Polls before giving up on a transfer. */
#define LCD_POLLS 2000000UL

/* ==== Private Variables =================================================== */

static const embrLiteLcd_t *s_pLcd  = NULL;
static bool                 s_bBusy = false;

/* ==== Private Function Implementations ==================================== */

static void
lcdSpiClockOn
(
    const SPI_TypeDef *pSpi
)
{
    if (pSpi == SPI1)
    {
        RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;
        (void)RCC->APB2ENR;
    }
    else if (pSpi == SPI2)
    {
        RCC->APB1ENR1 |= RCC_APB1ENR1_SPI2EN;
        (void)RCC->APB1ENR1;
    }
    else if (pSpi == SPI3)
    {
        RCC->APB1ENR1 |= RCC_APB1ENR1_SPI3EN;
        (void)RCC->APB1ENR1;
    }
    else
    {
        /* Unknown SPI instance. */
    }
}

static uint32_t
lcdChannelIndex
(
    void
)
{
    return (((uint32_t)s_pLcd->pDmaChannel & 0xFFUL) - LCD_DMA_CH_FIRST) /
           LCD_DMA_CH_SIZE;
}

static DMA_TypeDef *
lcdDma
(
    void
)
{
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    return (DMA_TypeDef *)((uint32_t)s_pLcd->pDmaChannel & ~0xFFUL);
}

static DMAMUX_Channel_TypeDef *
lcdDmamuxChannel
(
    void
)
{
    const uint32_t muxIdx =
        lcdChannelIndex() + ((lcdDma() == DMA2) ? 8UL : 0UL);
    /* NOLINTNEXTLINE(performance-no-int-to-ptr) */
    return (DMAMUX_Channel_TypeDef *)(DMAMUX1_BASE + (muxIdx * 4UL));
}

static void
lcdSendPolled
(
    const uint8_t *pData,
    uint32_t       len
)
{
    SPI_TypeDef *pSpi = s_pLcd->pSpi;
    for (uint32_t i = 0U; i < len; ++i)
    {
        while ((pSpi->SR & SPI_SR_TXE) == 0U)
        {
        }
        *(volatile uint8_t *)&pSpi->DR = pData[i];
    }
    while ((pSpi->SR & SPI_SR_TXE) == 0U)
    {
    }
    while ((pSpi->SR & SPI_SR_BSY) != 0U)
    {
    }
}

static void
lcdCommand
(
    uint8_t        cmd,
    const uint8_t *pParams,
    uint32_t       len
)
{
    embrLitePinWrite(s_pLcd->cs, false);
    embrLitePinWrite(s_pLcd->dc, false);
    lcdSendPolled(&cmd, 1U);
    embrLitePinWrite(s_pLcd->dc, true);
    lcdSendPolled(pParams, len);
}

static void
lcdCommandDone
(
    uint8_t        cmd,
    const uint8_t *pParams,
    uint32_t       len
)
{
    lcdCommand(cmd, pParams, len);
    embrLitePinWrite(s_pLcd->cs, true);
}

static void
lcdRange
(
    uint8_t  cmd,
    uint16_t from,
    uint16_t to
)
{
    const uint8_t range[4] = {
        (uint8_t)(from >> 8U),
        (uint8_t)from,
        (uint8_t)(to >> 8U),
        (uint8_t)to,
    };
    lcdCommandDone(cmd, range, sizeof(range));
}

/* ==== Public Function Implementations ===================================== */

void
embrLiteLcdInit
(
    const embrLiteLcd_t *pLcd
)
{
    s_pLcd = pLcd;
    embrLitePinOutput(pLcd->backlight, false);
    embrLitePinOutput(pLcd->cs, true);
    embrLitePinOutput(pLcd->dc, true);
    embrLitePinOutput(pLcd->rst, true);
    embrLitePinAlternate(pLcd->sck, pLcd->af);
    embrLitePinAlternate(pLcd->mosi, pLcd->af);
    lcdSpiClockOn(pLcd->pSpi);
    RCC->AHB1ENR |=
        RCC_AHB1ENR_DMAMUX1EN |
        ((lcdDma() == DMA1) ? RCC_AHB1ENR_DMA1EN : RCC_AHB1ENR_DMA2EN);
    (void)RCC->AHB1ENR;

    /* Master, mode 0, 8 bits (DS=7), FRXTH, MSB first, software NSS. */
    pLcd->pSpi->CR2 = (7UL << SPI_CR2_DS_Pos) | SPI_CR2_FRXTH;
    pLcd->pSpi->CR1 = SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI |
                      ((uint32_t)pLcd->spiBaudRate << SPI_CR1_BR_Pos) |
                      SPI_CR1_SPE;

    embrLitePinWrite(pLcd->rst, false);
    embrLiteClockDelayMs(20U);
    embrLitePinWrite(pLcd->rst, true);
    embrLiteClockDelayMs(120U);
    lcdCommandDone(LCD_CMD_SWRESET, NULL, 0U);
    embrLiteClockDelayMs(120U);
    lcdCommandDone(LCD_CMD_SLPOUT, NULL, 0U);
    embrLiteClockDelayMs(120U);
    const uint8_t colmod = LCD_COLMOD_RGB565;
    lcdCommandDone(LCD_CMD_COLMOD, &colmod, 1U);
    lcdCommandDone(LCD_CMD_MADCTL, &pLcd->madctl, 1U);
    lcdCommandDone(LCD_CMD_INVON, NULL, 0U);
    lcdCommandDone(LCD_CMD_NORON, NULL, 0U);
    lcdCommandDone(LCD_CMD_DISPON, NULL, 0U);
    embrLiteClockDelayMs(20U);
    embrLitePinWrite(pLcd->backlight, true);
}

void
embrLiteLcdWrite
(
    uint16_t  x0,
    uint16_t  y0,
    uint16_t  x1,
    uint16_t  y1,
    uint16_t *pPixels,
    uint32_t  count
)
{
    embrLiteLcdWait();
    for (uint32_t i = 0U; i < count; ++i)
    {
        pPixels[i] = (uint16_t)((pPixels[i] >> 8U) | (pPixels[i] << 8U));
    }
    lcdRange(LCD_CMD_CASET, x0, x1);
    lcdRange(LCD_CMD_RASET, y0, y1);
    lcdCommand(LCD_CMD_RAMWR, NULL, 0U);

    DMA_Channel_TypeDef *pCh   = s_pLcd->pDmaChannel;
    DMA_TypeDef         *pDma  = lcdDma();
    const uint32_t       shift = lcdChannelIndex() * 4U;

    pCh->CCR &= ~DMA_CCR_EN;
    while ((pCh->CCR & DMA_CCR_EN) != 0U)
    {
    }
    pDma->IFCR              = 0xFUL << shift;
    lcdDmamuxChannel()->CCR = s_pLcd->dmamuxReqId;
    pCh->CPAR               = (uint32_t)&s_pLcd->pSpi->DR;
    pCh->CMAR               = (uint32_t)pPixels;
    pCh->CNDTR              = count * 2U;
    pCh->CCR                = DMA_CCR_MINC | DMA_CCR_DIR;
    s_bBusy                 = true;
    __DSB();
    pCh->CCR          |= DMA_CCR_EN;
    s_pLcd->pSpi->CR2 |= SPI_CR2_TXDMAEN;
}

void
embrLiteLcdWait
(
    void
)
{
    if (!s_bBusy)
    {
        return;
    }
    DMA_TypeDef   *pDma = lcdDma();
    const uint32_t tcif = 0x2UL << (lcdChannelIndex() * 4U);
    for (uint32_t i = 0U; i < LCD_POLLS; ++i)
    {
        if (((pDma->ISR & tcif) != 0U) ||
            ((s_pLcd->pDmaChannel->CCR & DMA_CCR_EN) == 0U))
        {
            break;
        }
    }
    SPI_TypeDef *pSpi = s_pLcd->pSpi;
    while ((pSpi->SR & SPI_SR_TXE) == 0U)
    {
    }
    while ((pSpi->SR & SPI_SR_BSY) != 0U)
    {
    }
    pSpi->CR2 &= ~SPI_CR2_TXDMAEN;
    embrLitePinWrite(s_pLcd->cs, true);
    s_bBusy = false;
}

void
embrLiteLcdOff
(
    void
)
{
    if (s_pLcd != NULL)
    {
        embrLiteLcdWait();
        embrLitePinWrite(s_pLcd->backlight, false);
    }
}
