# Only the STM32G474 has a DAC among the reference boards.
if(NOT EMBR_HAL_BACKEND STREQUAL "stm32g4")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
