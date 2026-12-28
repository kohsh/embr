/**
 * @file bsp.c
 * @ingroup embr_reference_weact_g474_board
 * @brief The bare WeAct STM32G474CE as Embr Boot's STM32G4 port needs it:
 *        its 8 MHz crystal, its KEY button (PC13, active high) and USB-C
 *        (`PA11`/`PA12`).
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/weact_g474/board.h>
#include <embr/reference/weact_g474/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Variables =================================================== */

static const embrBootBsp_t kBsp = {
    .pLayout = NULL, /* set by embrRefWeActG474Bsp() */
    /* 8 MHz crystal: 170 MHz SYSCLK (Range 1 Boost, 4 WS), HSI48+CRS USB. */
    .clock =
        {
            .pllM         = 2U,
            .pllN         = 85U,
            .pllR         = 2U,
            .apb1Div      = 1U,
            .apb2Div      = 1U,
            .flashLatency = 4U,
            .bRange1Boost = true,
            .bUseHsi48Usb = true,
            .sysclkHz     = 170000000UL,
        },
    /* The KEY button connects PC13 to 3.3 V, and has no resistor: the pin pulls down. */
    .button = {.pin = {EMBR_LITE_PORT_C, 13U}, .bActiveLow = false},
    .usb =
        {
            .dm          = {EMBR_LITE_PORT_A, 11U},
            .dp          = {EMBR_LITE_PORT_A, 12U},
            .irqPriority = 6U,
        },
    .pLcd = NULL,
};

/* ==== Public Function Implementations ===================================== */

const embrBootBsp_t *
embrRefWeActG474Bsp
(
    void
)
{
    static embrBootBsp_t bsp;
    if (bsp.pLayout == NULL)
    {
        bsp         = kBsp;
        bsp.pLayout = embrRefWeActG474BoardLayout();
    }
    return &bsp;
}
