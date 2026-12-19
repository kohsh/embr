/**
 * @file board.c
 * @ingroup embr_board_rp2350_pico2
 * @brief The bare Raspberry Pi Pico 2 board clock descriptor.
 */

/* ==== Application Includes ================================================ */
#include <embr/board/rp2350_pico2/board.h>

/* ==== Standard Library Includes =========================================== */
#include <stddef.h>

/* ==== Public Variables ==================================================== */

const embrHalClockConfig_t embrBoardPico2Clock = {
    .sysClkHz       = EMBR_BOARD_PICO2_SYSCLK_HZ,
    .pBackendConfig = NULL,
};
