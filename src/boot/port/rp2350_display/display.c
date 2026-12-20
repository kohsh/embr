/**
 * @file display.c
 * @ingroup embr_boot_port_rp2350_display
 * @brief Text and a progress bar on the board's ST7789, drawn in 16-row
 *        bands.
 */

/* ==== Application Includes ================================================ */
#include <embr/boot/port/rp2350_display/display.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>
#include <string.h>

/* ==== Internal Prototypes (lcd_rp2350.c) ================================== */

extern void embrBootRp2350LcdInit(const embrLiteLcd_t *pLcd);
extern void embrBootRp2350LcdWrite(
    uint16_t        x0,
    uint16_t        y0,
    uint16_t        x1,
    uint16_t        y1,
    const uint16_t *pPixels,
    uint32_t        pixelCount
);
extern void embrBootRp2350LcdWait(void);
extern void embrBootRp2350LcdOff(void);

/* ==== Private Macros ====================================================== */

#define BAND_H 16U

#define GLYPH_W 5U
#define GLYPH_H 7U

#define COLOR_BG     0x0000U
#define COLOR_TITLE  0x07FFU
#define COLOR_TEXT   0xFFFFU
#define COLOR_DIM    0x8410U
#define COLOR_NOTICE 0xFD20U
#define COLOR_ALERT  0xF800U
#define COLOR_BAR    0x07E0U

#define TITLE_Y      20U
#define TITLE_SCALE  3U
#define LINE1_Y      70U
#define LINE2_Y      98U
#define TEXT_SCALE   2U
#define BAR_X        20U
#define BAR_Y        136U
#define BAR_H        24U
#define PERCENT_Y    168U
#define NOTICE_Y     196U
#define FOOTER_Y     226U
#define FOOTER_SCALE 1U

/* ==== Private Types ======================================================= */

typedef struct textItem
{
    const char *pText;
    uint16_t    y;
    uint16_t    scale;
    uint16_t    color;
} textItem_t;

/* ==== Private Variables =================================================== */

static const char kGlyphChars[] =
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.:-%/()";
static const uint8_t kGlyphs[][GLYPH_W] = {
    {0x00U, 0x00U, 0x00U, 0x00U, 0x00U}, {0x3EU, 0x51U, 0x49U, 0x45U, 0x3EU},
    {0x00U, 0x42U, 0x7FU, 0x40U, 0x00U}, {0x42U, 0x61U, 0x51U, 0x49U, 0x46U},
    {0x21U, 0x41U, 0x45U, 0x4BU, 0x31U}, {0x18U, 0x14U, 0x12U, 0x7FU, 0x10U},
    {0x27U, 0x45U, 0x45U, 0x45U, 0x39U}, {0x3CU, 0x4AU, 0x49U, 0x49U, 0x30U},
    {0x01U, 0x71U, 0x09U, 0x05U, 0x03U}, {0x36U, 0x49U, 0x49U, 0x49U, 0x36U},
    {0x06U, 0x49U, 0x49U, 0x29U, 0x1EU}, {0x7EU, 0x09U, 0x09U, 0x09U, 0x7EU},
    {0x7FU, 0x49U, 0x49U, 0x49U, 0x36U}, {0x3EU, 0x41U, 0x41U, 0x41U, 0x22U},
    {0x7FU, 0x41U, 0x41U, 0x22U, 0x1CU}, {0x7FU, 0x49U, 0x49U, 0x49U, 0x41U},
    {0x7FU, 0x09U, 0x09U, 0x09U, 0x01U}, {0x3EU, 0x41U, 0x49U, 0x49U, 0x7AU},
    {0x7FU, 0x08U, 0x08U, 0x08U, 0x7FU}, {0x00U, 0x41U, 0x7FU, 0x41U, 0x00U},
    {0x20U, 0x40U, 0x41U, 0x3FU, 0x01U}, {0x7FU, 0x08U, 0x14U, 0x22U, 0x41U},
    {0x7FU, 0x40U, 0x40U, 0x40U, 0x40U}, {0x7FU, 0x02U, 0x0CU, 0x02U, 0x7FU},
    {0x7FU, 0x04U, 0x08U, 0x10U, 0x7FU}, {0x3EU, 0x41U, 0x41U, 0x41U, 0x3EU},
    {0x7FU, 0x09U, 0x09U, 0x09U, 0x06U}, {0x3EU, 0x41U, 0x51U, 0x21U, 0x5EU},
    {0x7FU, 0x09U, 0x19U, 0x29U, 0x46U}, {0x46U, 0x49U, 0x49U, 0x49U, 0x31U},
    {0x01U, 0x01U, 0x7FU, 0x01U, 0x01U}, {0x3FU, 0x40U, 0x40U, 0x40U, 0x3FU},
    {0x1FU, 0x20U, 0x40U, 0x20U, 0x1FU}, {0x3FU, 0x40U, 0x38U, 0x40U, 0x3FU},
    {0x63U, 0x14U, 0x08U, 0x14U, 0x63U}, {0x03U, 0x04U, 0x78U, 0x04U, 0x03U},
    {0x61U, 0x51U, 0x49U, 0x45U, 0x43U}, {0x00U, 0x60U, 0x60U, 0x00U, 0x00U},
    {0x00U, 0x36U, 0x36U, 0x00U, 0x00U}, {0x08U, 0x08U, 0x08U, 0x08U, 0x08U},
    {0x23U, 0x13U, 0x08U, 0x64U, 0x62U}, {0x20U, 0x10U, 0x08U, 0x04U, 0x02U},
    {0x00U, 0x1CU, 0x22U, 0x41U, 0x00U}, {0x00U, 0x41U, 0x22U, 0x1CU, 0x00U},
};

static const embrLiteLcd_t *s_pLcd   = NULL;
static uint16_t             s_width  = 0U;
static bool                 s_bDrawn = false;
static embrBootScreen_t     s_shown;
static uint16_t             s_band[EMBR_BOOT_DISPLAY_MAX_WIDTH * BAND_H];

/* ==== Private Function Implementations ==================================== */

static const uint8_t *
glyphFor
(
    char ch
)
{
    for (size_t i = 0U; kGlyphChars[i] != '\0'; i++)
    {
        if (kGlyphChars[i] == ch)
        {
            return kGlyphs[i];
        }
    }
    return kGlyphs[0];
}

static uint16_t
textHeight
(
    const textItem_t *pItem
)
{
    return (uint16_t)(GLYPH_H * pItem->scale);
}

static void
fillRect
(
    uint16_t bandY,
    uint16_t x,
    uint16_t y,
    uint16_t w,
    uint16_t h,
    uint16_t color
)
{
    const uint16_t top    = (y > bandY) ? y : bandY;
    const uint16_t bottom = ((y + h) < (bandY + BAND_H))
                                ? (uint16_t)(y + h)
                                : (uint16_t)(bandY + BAND_H);
    const uint16_t right =
        ((x + w) < s_width) ? (uint16_t)(x + w) : (uint16_t)s_width;
    for (uint16_t row = top; row < bottom; row++)
    {
        uint16_t *pRow = &s_band[(size_t)(row - bandY) * s_width];
        for (uint16_t col = x; col < right; col++)
        {
            pRow[col] = color;
        }
    }
}

static void
drawText
(
    uint16_t          bandY,
    const textItem_t *pItem
)
{
    if ((pItem->pText == NULL) || ((pItem->y + textHeight(pItem)) <= bandY) ||
        (pItem->y >= (bandY + BAND_H)))
    {
        return;
    }
    const uint16_t advance = (uint16_t)((GLYPH_W + 1U) * pItem->scale);
    const size_t   len     = strlen(pItem->pText);
    const uint32_t width   = (uint32_t)len * advance;
    uint16_t x = (width < s_width) ? (uint16_t)((s_width - width) / 2U) : 0U;
    for (size_t i = 0U; (i < len) && ((x + advance) <= s_width); i++)
    {
        const uint8_t *pGlyph = glyphFor(pItem->pText[i]);
        for (uint16_t col = 0U; col < GLYPH_W; col++)
        {
            for (uint16_t row = 0U; row < GLYPH_H; row++)
            {
                if ((pGlyph[col] & (1U << row)) != 0U)
                {
                    fillRect(
                        bandY, (uint16_t)(x + (col * pItem->scale)),
                        (uint16_t)(pItem->y + (row * pItem->scale)),
                        pItem->scale, pItem->scale, pItem->color
                    );
                }
            }
        }
        x = (uint16_t)(x + advance);
    }
}

static void
formatPercent
(
    int8_t percent,
    char  *pOut
)
{
    size_t n = 0U;
    if (percent >= 100)
    {
        pOut[n++] = '1';
    }
    if (percent >= 10)
    {
        pOut[n++] = (char)('0' + ((percent / 10) % 10));
    }
    pOut[n++] = (char)('0' + (percent % 10));
    pOut[n++] = '%';
    pOut[n]   = '\0';
}

static void
renderBand
(
    uint16_t                bandY,
    const embrBootScreen_t *pScreen
)
{
    const uint16_t barW = (uint16_t)(s_width - (2U * BAR_X));
    for (size_t i = 0U; i < ((size_t)s_width * BAND_H); i++)
    {
        s_band[i] = COLOR_BG;
    }
    char percentText[5] = "";
    if (pScreen->percent >= 0)
    {
        formatPercent(pScreen->percent, percentText);
        const uint16_t fill =
            (uint16_t)(((uint32_t)(barW - 4U) * (uint32_t)pScreen->percent) /
                       100U);
        fillRect(bandY, BAR_X, BAR_Y, barW, BAR_H, COLOR_DIM);
        fillRect(
            bandY, BAR_X + 2U, BAR_Y + 2U, barW - 4U, BAR_H - 4U, COLOR_BG
        );
        fillRect(bandY, BAR_X + 2U, BAR_Y + 2U, fill, BAR_H - 4U, COLOR_BAR);
    }
    const textItem_t items[] = {
        {pScreen->pTitle, TITLE_Y, TITLE_SCALE, COLOR_TITLE},
        {pScreen->pLine1, LINE1_Y, TEXT_SCALE, COLOR_TEXT},
        {pScreen->pLine2, LINE2_Y, TEXT_SCALE, COLOR_TEXT},
        {(pScreen->percent >= 0) ? percentText : NULL, PERCENT_Y, TEXT_SCALE,
         COLOR_TEXT},
        {pScreen->pNotice, NOTICE_Y, TEXT_SCALE,
         pScreen->bAlert ? COLOR_ALERT : COLOR_NOTICE},
        {pScreen->pFooter, FOOTER_Y, FOOTER_SCALE, COLOR_DIM},
    };
    for (size_t i = 0U; i < (sizeof items / sizeof items[0]); i++)
    {
        drawText(bandY, &items[i]);
    }
}

static bool
bandHits
(
    uint16_t bandY,
    uint16_t y,
    uint16_t h
)
{
    return (y < (bandY + BAND_H)) && ((y + h) > bandY);
}

static bool
bandChanged
(
    uint16_t                bandY,
    const embrBootScreen_t *pScreen
)
{
    if (!s_bDrawn)
    {
        return true;
    }
    const embrBootScreen_t *pOld  = &s_shown;
    const uint16_t          textH = (uint16_t)(GLYPH_H * TEXT_SCALE);
    return ((pOld->pTitle != pScreen->pTitle) &&
            bandHits(bandY, TITLE_Y, (uint16_t)(GLYPH_H * TITLE_SCALE))) ||
           ((pOld->pLine1 != pScreen->pLine1) &&
            bandHits(bandY, LINE1_Y, textH)) ||
           ((pOld->pLine2 != pScreen->pLine2) &&
            bandHits(bandY, LINE2_Y, textH)) ||
           ((pOld->percent != pScreen->percent) &&
            bandHits(bandY, BAR_Y, (uint16_t)(PERCENT_Y + textH - BAR_Y))) ||
           (((pOld->pNotice != pScreen->pNotice) ||
             (pOld->bAlert != pScreen->bAlert)) &&
            bandHits(bandY, NOTICE_Y, textH)) ||
           ((pOld->pFooter != pScreen->pFooter) &&
            bandHits(bandY, FOOTER_Y, (uint16_t)(GLYPH_H * FOOTER_SCALE)));
}

/* ==== Public Function Implementations ===================================== */

bool
embrBootDisplayInit
(
    const embrLiteLcd_t *pLcd
)
{
    if ((pLcd == NULL) || (pLcd->width > EMBR_BOOT_DISPLAY_MAX_WIDTH) ||
        ((pLcd->height % BAND_H) != 0U))
    {
        return false;
    }
    s_pLcd  = pLcd;
    s_width = pLcd->width;
    embrBootRp2350LcdInit(pLcd);
    return true;
}

void
embrBootDisplayDraw
(
    const embrBootScreen_t *pScreen
)
{
    if ((s_pLcd == NULL) || (pScreen == NULL))
    {
        return;
    }
    for (uint16_t bandY = 0U; bandY < s_pLcd->height;
         bandY          = (uint16_t)(bandY + BAND_H))
    {
        if (!bandChanged(bandY, pScreen))
        {
            continue;
        }
        embrBootRp2350LcdWait();
        renderBand(bandY, pScreen);
        embrBootRp2350LcdWrite(
            0U, bandY, (uint16_t)(s_width - 1U),
            (uint16_t)(bandY + BAND_H - 1U), s_band, (uint32_t)s_width * BAND_H
        );
    }
    s_shown  = *pScreen;
    s_bDrawn = true;
}

void
embrBootDisplayStop
(
    void
)
{
    embrBootRp2350LcdOff();
}
