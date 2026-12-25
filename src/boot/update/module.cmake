# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(boot_update
  VERSION 1.3.1
  REQUIRES
    boot_protocol 1.0
    boot_image 1.0
    link_transport 1.0
    link_serial 1.0
    link_pairing 1.0
)
