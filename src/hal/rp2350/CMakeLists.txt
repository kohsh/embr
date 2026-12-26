include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_rp2350 (`embr::hal_rp2350`): the HAL on Raspberry Pi Pico SDK
#   2.x for RP2350 (ARM Cortex-M33 and Hazard3 RISC-V). Pico SDK headers stay
#   private: drivers and apps see only embr::hal. C11, firmware only.

# Always there: GPIO, the clocks and the tick.
set(_embr_hal_sources chip.c gpio.c pin_route.h system.c timebase.c)
set(_embr_hal_libraries
  pico_stdlib
  hardware_clocks
  hardware_flash
  hardware_gpio
  hardware_irq
  hardware_resets
  hardware_sync
  hardware_timer
  hardware_watchdog
)
embr_hal_peripheral(flash SOURCES flash.c)
embr_hal_peripheral(watchdog SOURCES watchdog.c)
embr_hal_peripheral(pwm SOURCES pwm.c LIBRARIES hardware_pwm)
embr_hal_peripheral(quad_timer SOURCES quad_timer.c LIBRARIES hardware_pio)
embr_hal_peripheral(spi SOURCES spi.c LIBRARIES hardware_spi hardware_dma)
embr_hal_peripheral(uart SOURCES uart.c LIBRARIES hardware_uart)
embr_hal_peripheral(usb_pcd SOURCES usb_pcd.c)
set(embr_hal_rp2350_sources ${_embr_hal_sources})

add_library(embr_hal_rp2350 STATIC ${embr_hal_rp2350_sources})
add_library(embr::hal_rp2350 ALIAS embr_hal_rp2350)

embr_hal_has(_embr_quad quad_timer)
if(_embr_quad)
  pico_generate_pio_header(embr_hal_rp2350
    ${CMAKE_CURRENT_LIST_DIR}/quadrature_encoder.pio
  )
endif()

target_link_libraries(embr_hal_rp2350 PUBLIC embr::hal)
embr_target_link_pico_sdk(embr_hal_rp2350 ${_embr_hal_libraries})

target_compile_features(embr_hal_rp2350 PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_hal_rp2350_sources})
embr_enable_fatal_link_warnings(embr_hal_rp2350)
