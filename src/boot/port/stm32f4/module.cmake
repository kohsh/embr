# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_port_stm32f4
  VERSION 0.1.0
  REQUIRES
    boot_core 0.1
    boot_contract 0.1
)

embr_module(boot_port_stm32f4_display
  VERSION 0.1.0
  REQUIRES
    boot_port_stm32f4 0.1
)
