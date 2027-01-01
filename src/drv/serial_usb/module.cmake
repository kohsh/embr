# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_serial_usb
  VERSION 2.1.0
  REQUIRES
    hal 3.2
    os 3.0
)
embr_module_uses(drv_serial_usb usb_pcd)
