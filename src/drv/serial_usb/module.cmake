# The module's version and what it needs (cmake/EmbrModule.cmake).

embr_module(drv_serial_usb
  VERSION 2.0.1
  REQUIRES
    hal 3.0
    os 3.0
)
embr_module_uses(drv_serial_usb usb_pcd)
