# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_encoder
  VERSION 1.0.1
  REQUIRES
    hal 3.0
)
embr_module_uses(drv_encoder gpio quad_timer)
