# The ESP32s can't be turned off yet.
if(NOT EMBR_HAL_BACKEND MATCHES "^(stm32|rp2350)")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
