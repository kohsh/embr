include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(backlight
  SOURCES
    backlight.c
    include/embr/drv/backlight/backlight.h
)
