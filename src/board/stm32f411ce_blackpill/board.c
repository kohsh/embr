/**
 * @file board.c
 * @ingroup embr_board_stm32f411ce_blackpill
 * @brief The Black Pill's clock tree.
 */

/* ==== Library Includes ==================================================== */
#include <embr/board/stm32f411ce_blackpill/board.h>

/* ==== Public Variables ==================================================== */

const embrHalClockConfig_t embrBoardBlackPillClock = {
    .pllM            = 25U,
    .pllN            = 192U,
    .pllP            = 2U,
    .pllQ            = 4U,
    .ahbDiv          = 1U,
    .apb1Div         = 2U,
    .apb2Div         = 1U,
    .flashWaitStates = 3U,
    .voltageScale    = 1U,
};
