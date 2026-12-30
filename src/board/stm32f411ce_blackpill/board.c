/**
 * @file board.c
 * @ingroup embr_board_stm32f411ce_blackpill
 * @brief The Black Pill's clock tree.
 */

/* ==== Library Includes ==================================================== */
#include <embr/board/stm32f411ce_blackpill/board.h>
#include <embr/hal/stm32f4/clock.h>

/* ==== Application Includes ================================================ */
#include "../stm32_common/stm32_board.h"

/* ==== Private Constants =================================================== */

static const embrHalStm32ClockConfig_t kBlackPillStm32Clock = {
    .pllM            = 25U,
    .pllN            = 192U,
    .pllP            = 2U,
    .pllQ            = 4U,
    .pllR            = 0U,
    .ahbDiv          = 1U,
    .apb1Div         = 2U,
    .apb2Div         = 1U,
    .flashWaitStates = 3U,
    .voltageScale    = 1U,
    .bUseHsi48Usb    = false,
};

/* ==== Public Variables ==================================================== */

const embrHalClockConfig_t embrBoardBlackPillClock = {
    .sysClkHz       = EMBR_BOARD_BLACKPILL_SYSCLK_HZ,
    .pBackendConfig = &kBlackPillStm32Clock,
};

/* ==== Public Function Implementations ===================================== */

void
embrBoardBlackPillSetFaultHook
(
    embrBoardBlackPillFaultHook_t hook
)
{
    embrBoardStm32SetFaultHook(hook);
}
