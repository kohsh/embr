include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(led
  SOURCES
    led.c
    include/embr/drv/led/led.h
)
