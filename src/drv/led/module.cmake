# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_led
  VERSION 1.0.1
  REQUIRES
    hal 3.2
)
embr_module_uses(drv_led gpio)
