/**
 * @file lcd_rp2350.c
 * @ingroup embr_boot_port_rp2350_display
 * @brief Minimal ST7789 SPI/GPIO/PWM helper for RP2350 bootloader display.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/rp2350/platform.h>
#include <embr/boot/port/rp2350_display/display.h>

/* ==== System Includes ===================================================== */
#include <hardware/gpio.h>
#include <hardware/pwm.h>
#include <hardware/spi.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Internal Prototypes (shared with display.c) ========================= */

void embrBootRp2350LcdInit(const embrLiteLcd_t *pLcd);
void embrBootRp2350LcdWrite(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    uint32_t        pixelCount
);
void embrBootRp2350LcdWait(void);
void embrBootRp2350LcdOff(void);

/* ==== Private Variables =================================================== */

static const embrLiteLcd_t *s_pLcd = NULL;
static spi_inst_t          *s_pSpi = NULL;

/* ==== Private Function Implementations ==================================== */

static void
lcdCmd
(
    uint8_t cmd
)
{
    gpio_put(s_pLcd->dc.gpio, false);
    gpio_put(s_pLcd->cs.gpio, false);
    (void)spi_write_blocking(s_pSpi, &cmd, 1U);
    gpio_put(s_pLcd->cs.gpio, true);
}

static void
lcdData
(
    const uint8_t *pData,
    size_t         len
)
{
    gpio_put(s_pLcd->dc.gpio, true);
    gpio_put(s_pLcd->cs.gpio, false);
    (void)spi_write_blocking(s_pSpi, pData, len);
    gpio_put(s_pLcd->cs.gpio, true);
}

static void
lcdWindow
(
    uint16_t x0,
    uint16_t y0,
    uint16_t x1,
    uint16_t y1
)
{
    const uint8_t caset[4] = {
        (uint8_t)(x0 >> 8U),
        (uint8_t)(x0 & 0xFFU),
        (uint8_t)(x1 >> 8U),
        (uint8_t)(x1 & 0xFFU),
    };
    const uint8_t raset[4] = {
        (uint8_t)(y0 >> 8U),
        (uint8_t)(y0 & 0xFFU),
        (uint8_t)(y1 >> 8U),
        (uint8_t)(y1 & 0xFFU),
    };
    lcdCmd(0x2AU);
    lcdData(caset, sizeof(caset));
    lcdCmd(0x2BU);
    lcdData(raset, sizeof(raset));
    lcdCmd(0x2CU);
}

/* ==== Internal Function Implementations =================================== */

void
embrBootRp2350LcdInit
(
    const embrLiteLcd_t *pLcd
)
{
    s_pLcd = pLcd;
    s_pSpi = (pLcd->spiInstance == 1U) ? spi1 : spi0;

    const uint32_t baud = (pLcd->baudHz != 0U) ? pLcd->baudHz : 20000000UL;
    (void)spi_init(s_pSpi, baud);
    spi_set_format(s_pSpi, 8U, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(pLcd->sck.gpio, GPIO_FUNC_SPI);
    gpio_set_function(pLcd->mosi.gpio, GPIO_FUNC_SPI);

    gpio_init(pLcd->cs.gpio);
    gpio_put(pLcd->cs.gpio, true);
    gpio_set_dir(pLcd->cs.gpio, GPIO_OUT);

    gpio_init(pLcd->dc.gpio);
    gpio_put(pLcd->dc.gpio, true);
    gpio_set_dir(pLcd->dc.gpio, GPIO_OUT);

    gpio_init(pLcd->rst.gpio);
    gpio_put(pLcd->rst.gpio, true);
    gpio_set_dir(pLcd->rst.gpio, GPIO_OUT);

    gpio_set_function(pLcd->backlight.gpio, GPIO_FUNC_PWM);
    const uint slice = pwm_gpio_to_slice_num(pLcd->backlight.gpio);
    const uint chan  = pwm_gpio_to_channel(pLcd->backlight.gpio);
    pwm_config cfg   = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, 99U);
    pwm_init(slice, &cfg, true);
    pwm_set_chan_level(slice, chan, 100U);

    gpio_put(pLcd->rst.gpio, false);
    embrLiteClockDelayMs(20U);
    gpio_put(pLcd->rst.gpio, true);
    embrLiteClockDelayMs(120U);

    lcdCmd(0x01U); /* SWRESET */
    embrLiteClockDelayMs(120U);
    lcdCmd(0x11U); /* SLPOUT */
    embrLiteClockDelayMs(120U);

    const uint8_t colmod = 0x55U; /* RGB565 */
    lcdCmd(0x3AU);
    lcdData(&colmod, 1U);

    const uint8_t madctl = pLcd->madctl;
    lcdCmd(0x36U);
    lcdData(&madctl, 1U);

    lcdCmd(0x21U); /* INVON */
    lcdCmd(0x29U); /* DISPON */
}

void
embrBootRp2350LcdWrite
(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    uint32_t        pixelCount
)
{
    if (s_pLcd == NULL || s_pSpi == NULL || pPixels == NULL || pixelCount == 0U)
    {
        return;
    }
    lcdWindow(x0, y0, x1, y1);
    gpio_put(s_pLcd->dc.gpio, true);
    gpio_put(s_pLcd->cs.gpio, false);
    for (uint32_t i = 0U; i < pixelCount; ++i)
    {
        const uint16_t px       = pPixels[i];
        const uint8_t  bytes[2] = {(uint8_t)(px >> 8U), (uint8_t)(px & 0xFFU)};
        (void)spi_write_blocking(s_pSpi, bytes, 2U);
    }
    gpio_put(s_pLcd->cs.gpio, true);
}

void
embrBootRp2350LcdWait
(
    void
)
{
}

void
embrBootRp2350LcdOff
(
    void
)
{
    if (s_pLcd == NULL)
    {
        return;
    }
    const uint slice = pwm_gpio_to_slice_num(s_pLcd->backlight.gpio);
    const uint chan  = pwm_gpio_to_channel(s_pLcd->backlight.gpio);
    pwm_set_chan_level(slice, chan, 0U);
}
