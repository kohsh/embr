if(EMBR_OS_BACKEND STREQUAL "none")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES embr::os_hal embr::os_backend)
