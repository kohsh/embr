# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_stm32g4
  VERSION 1.0.1
  REQUIRES
    boot_core 2.0
    boot_contract 2.0
    hal 3.0
    lite_stm32g4 1.0
)
