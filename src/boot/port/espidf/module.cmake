# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_espidf
  VERSION 1.0.0
  REQUIRES
    boot_core 2.0
    boot_contract 2.0
    lite_dwc2 1.0
)
