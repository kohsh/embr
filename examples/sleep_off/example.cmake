# The other chips can't be turned off yet.
if(NOT EMBR_HAL_BACKEND MATCHES "^stm32")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
