# Tasks that share a UART need the lock.
if(NOT EMBR_HAL_THREAD_SAFE OR EMBR_OS_BACKEND STREQUAL "none")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES embr::os_backend)
