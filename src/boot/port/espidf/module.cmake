# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_espidf
  VERSION 1.1.0
  REQUIRES
    boot_core 2.1
    boot_contract 2.1
    lite_dwc2 1.0
)
