# On the ESP32s: python3 embr.py --run examples --example os_sleep --auto-sleep
if(EMBR_OS_BACKEND STREQUAL "none" OR (EMBR_OS_BACKEND STREQUAL "espidf" AND NOT EMBR_ESPIDF_AUTO_SLEEP))
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES embr::os_hal embr::os_backend)
