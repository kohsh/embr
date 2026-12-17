# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(link_secure
  VERSION 1.0.0
  REQUIRES
    link_transport 1.0
    link_channel 1.0
    link_pairing 1.0
)
