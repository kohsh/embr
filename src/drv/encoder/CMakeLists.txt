include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(encoder
  SOURCES
    encoder.c
    include/embr/drv/encoder/encoder.h
)
