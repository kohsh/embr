include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_stm32f411ce_blackpill (`embr::board_stm32f411ce_blackpill`):
#   the bare WeAct STM32F411CE Black Pill (embr_board_stm32(),
#   src/board/stm32_common). Firmware only.

embr_board_stm32(stm32f411ce_blackpill HAL hal_stm32f4 DEVICE F411xE CHIP F411CE)
