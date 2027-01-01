# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_sim
  VERSION 1.0.0
  REQUIRES
    boot_core 2.1
    boot_contract 2.2
    boot_image 1.0
    boot_protocol 1.1
    boot_update 1.4
)
