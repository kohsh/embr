# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_spi_nor
  VERSION 1.0.0
  REQUIRES
    hal 3.0
)
embr_module_uses(drv_spi_nor gpio spi)
