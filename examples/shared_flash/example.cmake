# On the RP2350, whose flash can't be read while it is written: with --cores 2, not by the other
# core either.
if(NOT EMBR_HAL_BACKEND STREQUAL "rp2350" OR NOT EMBR_OS_BACKEND STREQUAL "freertos")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES embr::os_backend)
