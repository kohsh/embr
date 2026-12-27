include(EmbrFuzz)

add_library(embr_drv_fakes INTERFACE)
target_include_directories(embr_drv_fakes
  INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../tests"
)
target_link_libraries(embr_drv_fakes INTERFACE embr::os_host)

embr_add_fuzzer(f14_usb_serial
  SOURCES f14_usb_serial.cpp
  LIBS embr::drv_serial_usb embr_drv_fakes
  CORPUS corpus/f14_usb_serial
)

embr_add_fuzzer(f16_uart
  SOURCES f16_uart.cpp
  LIBS embr::drv_serial_uart embr_drv_fakes
  CORPUS corpus/f16_uart
)

embr_add_fuzzer(f17_encoder
  SOURCES f17_encoder.cpp
  LIBS embr::drv_encoder embr::os embr_drv_fakes
  CORPUS corpus/f17_encoder
)

embr_add_fuzzer(f18_display
  SOURCES f18_display.cpp
  LIBS embr::drv_st7789 embr_drv_fakes
  CORPUS corpus/f18_display
)
