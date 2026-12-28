# The ESP32s refuse to sleep by ESP-IDF's own check, and take seconds for each start.
if(NOT EMBR_HAL_BACKEND MATCHES "^(stm32|rp2350)")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
