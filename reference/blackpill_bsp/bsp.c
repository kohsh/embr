/**
 * @file bsp.c
 * @ingroup embr_reference_blackpill_board
 * @brief The bare STM32F411CE Black Pill as Embr Boot's STM32F4 port needs
 *        it: its 25 MHz crystal, its KEY button (PA0, active low) and USB-C
 *        (`PA11`/`PA12`). The example to copy when writing a board's BSP.
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/blackpill/board.h>
#include <embr/reference/blackpill/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Variables =================================================== */

static const embrBootBsp_t kBsp = {
    .pLayout = NULL, /* set by embrRefBlackPillBsp() */
    /* 25 MHz crystal: 96 MHz SYSCLK, 48 MHz USB and APB1. */
    .clock =
        {
            .pllM         = 25U,
            .pllN         = 192U,
            .pllP         = 2U,
            .pllQ         = 4U,
            .apb1Div      = 2U,
            .flashLatency = 3U,
            .sysclkHz     = 96000000UL,
        },
    /* The KEY button on PA0, active low. */
    .button = {.pin = {EMBR_LITE_PORT_A, 0U}, .bActiveLow = true},
    .usb =
        {
            .dm          = {EMBR_LITE_PORT_A, 11U},
            .dp          = {EMBR_LITE_PORT_A, 12U},
            .af          = 10U,
            .irqPriority = 6U,
        },
    .pLcd = NULL,
};

/* ==== Public Function Implementations ===================================== */

const embrBootBsp_t *
embrRefBlackPillBsp
(
    void
)
{
    static embrBootBsp_t bsp;
    if (bsp.pLayout == NULL)
    {
        bsp         = kBsp;
        bsp.pLayout = embrRefBlackPillBoardLayout();
    }
    return &bsp;
}
