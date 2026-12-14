# Embr's own test firmware and data on its reference board, the STM32F411CE
# Black Pill. Used by Embr's tests and CI, and the example to copy when
# porting a board; products never link it.

add_subdirectory(blackpill_bsp)
if(EMBR_TARGET STREQUAL "firmware")
  add_subdirectory(boot)
endif()
