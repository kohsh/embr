include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(bme280
  SOURCES
    bme280.c
    include/embr/drv/bme280/bme280.h
)
