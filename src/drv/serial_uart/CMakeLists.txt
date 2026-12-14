include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

embr_add_driver(serial_uart OS
  SOURCES
    serial_uart.c
    include/embr/drv/serial_uart/serial_uart.h
)
