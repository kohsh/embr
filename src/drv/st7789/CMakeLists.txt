include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(st7789 OS
  SOURCES
    st7789.c
    include/embr/drv/st7789/st7789.h
    include/embr/drv/st7789/display_types.h
)
