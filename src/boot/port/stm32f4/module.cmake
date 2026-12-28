# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_stm32f4
  VERSION 2.1.0
  REQUIRES
    boot_core 2.1
    boot_contract 2.1
    hal 3.0
    lite_stm32f4 1.1
)
