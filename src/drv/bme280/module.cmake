# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_bme280
  VERSION 1.0.0
  REQUIRES
    hal 3.0
)
embr_module_uses(drv_bme280 i2c)
