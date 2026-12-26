# The bare boards: start-up, linker script, fault handlers, system calls and
# clock tree, with no product pins. Firmware only.

if(EMBR_TARGET STREQUAL "firmware")
  include(stm32_common/EmbrBoardStm32.cmake)
  if(EMBR_HAL_BACKEND STREQUAL "stm32f4")
    embr_add_module(board_stm32f411ce_blackpill stm32f411ce_blackpill)
  elseif(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    embr_add_module(board_stm32g474ce_weact stm32g474ce_weact)
  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    embr_add_module(board_rp2350_pico2 rp2350_pico2)
  endif()
endif()
