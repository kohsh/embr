# The STM32s are the first whose clocks the HAL can stop.
if(NOT EMBR_HAL_BACKEND MATCHES "^stm32")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
