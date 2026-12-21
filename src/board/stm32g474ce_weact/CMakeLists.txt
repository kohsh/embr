include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_stm32g474ce_weact (`embr::board_stm32g474ce_weact`):
#   the bare WeAct STM32G474CE core board (embr_board_stm32(),
#   src/board/stm32_common). Firmware only.

embr_board_stm32(stm32g474ce_weact HAL hal_stm32g4 DEVICE G474xx CHIP G474CE)
