# The STM32F411 is the first whose clocks the HAL can stop.
if(NOT EMBR_HAL_BACKEND STREQUAL "stm32f4")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
