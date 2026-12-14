include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(serial_usb OS
  SOURCES
    serial_usb.c
    include/embr/drv/serial_usb/serial_usb.h
)
