include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_espidf (`embr::hal_espidf`): the HAL on ESP-IDF v5.4 drivers for
#   the ESP32-P4 and ESP32-S3 (GPIO, LEDC PWM, PCNT quadrature timers, SPI
#   master with DMA, UART, esp_timer timebase, system, and the DWC2 USB OTG
#   device controller through embr::lite_dwc2). ESP-IDF headers stay private:
#   drivers and apps see only embr::hal. C11, firmware only.

# Always there: GPIO, the clocks and the tick. ESP-IDF's components are chosen
# the same way in cmake/EmbrEspIdf.cmake.
set(_embr_hal_sources chip.c gpio.c pin_route.h system.c timebase.c)
set(_embr_hal_libraries
  idf::freertos
  idf::esp_driver_gpio
  idf::esp_timer
  idf::esp_system
  idf::esp_hw_support
  idf::esp_rom
  idf::hal
  idf::soc
)
embr_hal_peripheral(flash SOURCES flash.c LIBRARIES idf::spi_flash)
embr_hal_peripheral(watchdog SOURCES watchdog.c)
embr_hal_peripheral(pwm SOURCES pwm.c LIBRARIES idf::esp_driver_ledc)
embr_hal_peripheral(quad_timer SOURCES quad_timer.c LIBRARIES idf::esp_driver_pcnt)
embr_hal_peripheral(spi SOURCES spi.c LIBRARIES idf::esp_driver_spi)
embr_hal_peripheral(uart SOURCES uart.c LIBRARIES idf::esp_driver_uart)
embr_hal_peripheral(usb_pcd SOURCES usb_pcd.c LIBRARIES idf::usb embr::lite_dwc2)
set(embr_hal_espidf_sources ${_embr_hal_sources})

add_library(embr_hal_espidf STATIC ${embr_hal_espidf_sources})
add_library(embr::hal_espidf ALIAS embr_hal_espidf)

target_link_libraries(embr_hal_espidf
  PUBLIC
    embr::hal
  PRIVATE
    ${_embr_hal_libraries}
)

target_compile_features(embr_hal_espidf PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_hal_espidf)
