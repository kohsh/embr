/**
 * @file dormant.c
 * @brief The DORMANT state (RP2350 datasheet, 6.5.3 and 8.2.6). By registers: the SDK can only
 *        set all clocks up anew, for the frequencies of its own choice.
 */

/* ==== Application Includes ================================================ */
#include "dormant.h"

/* ==== Library Includes ==================================================== */
#include <hardware/clocks.h>
#include <hardware/pll.h>
#include <hardware/structs/clocks.h>
#include <hardware/structs/pll.h>
#include <hardware/xosc.h>

/* ==== Standard Library Includes =========================================== */
#include <stdint.h>

/* ==== Constants =========================================================== */

#define PLL_OFF                                                                \
    (PLL_PWR_PD_BITS | PLL_PWR_VCOPD_BITS | PLL_PWR_POSTDIVPD_BITS |           \
     PLL_PWR_DSMPD_BITS)

/** The clocks with an enable, all of which may hang on a PLL. */
static const clock_handle_t kGated[] = {clk_peri, clk_hstx, clk_usb, clk_adc};
#define GATED (sizeof kGated / sizeof kGated[0])

/* ==== Forward Declarations ================================================ */

static void s_selectRef(uint32_t source);
static void s_selectSys(uint32_t source);
static void s_startPll(pll_hw_t *pPll, uint32_t power);

/* ==== Function Implementations ============================================ */

void
embrHalRp2350Dormant
(
    void
)
{
    const uint32_t ref =
        clocks_hw->clk[clk_ref].ctrl & CLOCKS_CLK_REF_CTRL_SRC_BITS;
    const uint32_t sys =
        clocks_hw->clk[clk_sys].ctrl & CLOCKS_CLK_SYS_CTRL_SRC_BITS;
    const uint32_t sysPower = pll_sys_hw->pwr;
    const uint32_t usbPower = pll_usb_hw->pwr;
    uint32_t       gated[GATED];

    for (uint32_t i = 0U; i < GATED; ++i)
    {
        gated[i] = clocks_hw->clk[kGated[i]].ctrl;
        hw_clear_bits(
            &clocks_hw->clk[kGated[i]].ctrl, CLOCKS_CLK_PERI_CTRL_ENABLE_BITS
        );
    }
    s_selectRef(CLOCKS_CLK_REF_CTRL_SRC_VALUE_XOSC_CLKSRC);
    s_selectSys(CLOCKS_CLK_SYS_CTRL_SRC_VALUE_CLK_REF);
    // They would lose their lock without the crystal, and run anywhere.
    pll_sys_hw->pwr = PLL_OFF;
    pll_usb_hw->pwr = PLL_OFF;

    xosc_dormant(); // Returns once the crystal is stable again

    s_startPll(pll_sys_hw, sysPower);
    s_startPll(pll_usb_hw, usbPower);
    s_selectSys(sys);
    s_selectRef(ref);
    for (uint32_t i = 0U; i < GATED; ++i)
    {
        clocks_hw->clk[kGated[i]].ctrl = gated[i];
    }
}

/* ==== Static Function Implementations ===================================== */

/** @brief Without a glitch: the one before runs until the new one does. */
static void
s_selectRef
(
    uint32_t source
)
{
    hw_write_masked(
        &clocks_hw->clk[clk_ref].ctrl, source, CLOCKS_CLK_REF_CTRL_SRC_BITS
    );
    while ((clocks_hw->clk[clk_ref].selected & (1UL << source)) == 0U)
    {
    }
}

static void
s_selectSys
(
    uint32_t source
)
{
    hw_write_masked(
        &clocks_hw->clk[clk_sys].ctrl, source, CLOCKS_CLK_SYS_CTRL_SRC_BITS
    );
    while ((clocks_hw->clk[clk_sys].selected & (1UL << source)) == 0U)
    {
    }
}

/** @brief Its dividers are still there. The last one may only start once it has locked. */
static void
s_startPll
(
    pll_hw_t *pPll,
    uint32_t  power
)
{
    if ((power & PLL_PWR_PD_BITS) != 0U)
    {
        return; // It was off
    }
    pPll->pwr = power | PLL_PWR_POSTDIVPD_BITS;
    while ((pPll->cs & PLL_CS_LOCK_BITS) == 0U)
    {
    }
    pPll->pwr = power;
}
