# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_st7789
  VERSION 1.0.1
  REQUIRES
    hal 3.0
    os 1.0
)
embr_module_uses(drv_st7789 gpio spi)
