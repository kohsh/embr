# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_stm32f4
  VERSION 1.0.0
  REQUIRES
    boot_core 1.0
    boot_contract 1.0
    lite_stm32f4 1.0
)
