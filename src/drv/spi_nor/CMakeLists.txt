include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(spi_nor
  SOURCES
    spi_nor.c
    include/embr/drv/spi_nor/spi_nor.h
)
