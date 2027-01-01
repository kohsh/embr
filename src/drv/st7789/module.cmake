# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_st7789
  VERSION 2.0.2
  REQUIRES
    hal 3.2
    os 3.0
)
embr_module_uses(drv_st7789 gpio spi)
