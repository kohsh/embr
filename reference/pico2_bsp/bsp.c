/**
 * @file bsp.c
 * @ingroup embr_reference_pico2_board
 * @brief The bare Pico 2 as Embr Boot's RP2350 port needs it: 150 MHz clock,
 *        GP22 active-low button, and USB.
 */

/* ==== Application Includes ================================================ */
#include <embr/reference/pico2/board.h>
#include <embr/reference/pico2/bsp.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Private Variables =================================================== */

static const embrBootBsp_t kBsp = {
    .pLayout = NULL,
    .clock   = {.sysclkHz = 150000000UL},
    .button  = {.pin = {22U}, .bActiveLow = true},
    .usb     = {.irqPriority = 0x80U},
    .pLcd    = NULL,
};

/* ==== Public Function Implementations ===================================== */

const embrBootBsp_t *
embrRefPico2Bsp
(
    void
)
{
    static embrBootBsp_t bsp;
    if (bsp.pLayout == NULL)
    {
        bsp = kBsp;
#if defined(__riscv)
        bsp.pLayout = embrRefPico2BoardLayout(EMBR_BOOT_ARCH_RISCV);
#else
        bsp.pLayout = embrRefPico2BoardLayout(EMBR_BOOT_ARCH_ARM_CORTEX_M);
#endif
    }
    return &bsp;
}
