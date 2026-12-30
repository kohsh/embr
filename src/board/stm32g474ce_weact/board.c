/**
 * @file board.c
 * @ingroup embr_board_stm32g474ce_weact
 * @brief The WeAct STM32G474CE's clock tree.
 */

/* ==== Library Includes ==================================================== */
#include <embr/board/stm32g474ce_weact/board.h>
#include <embr/hal/stm32g4/clock.h>

/* ==== Application Includes ================================================ */
#include "../stm32_common/stm32_board.h"

/* ==== Private Constants =================================================== */

static const embrHalStm32ClockConfig_t kWeActG474Stm32Clock = {
    .pllM            = 2U,
    .pllN            = 85U,
    .pllP            = 2U,
    .pllQ            = 2U,
    .pllR            = 2U,
    .ahbDiv          = 1U,
    .apb1Div         = 1U,
    .apb2Div         = 1U,
    .flashWaitStates = 4U,
    .voltageScale    = 1U,
    .bUseHsi48Usb    = true,
};

/* ==== Public Variables ==================================================== */

const embrHalClockConfig_t embrBoardWeActG474Clock = {
    .sysClkHz       = EMBR_BOARD_WEACT_G474_SYSCLK_HZ,
    .pBackendConfig = &kWeActG474Stm32Clock,
};

/* ==== Public Function Implementations ===================================== */

void
embrBoardWeActG474SetFaultHook
(
    embrBoardWeActG474FaultHook_t hook
)
{
    embrBoardStm32SetFaultHook(hook);
}
