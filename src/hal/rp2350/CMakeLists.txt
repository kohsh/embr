include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_hal_rp2350 (`embr::hal_rp2350`): the HAL on Raspberry Pi Pico SDK
#   2.x for RP2350 (ARM Cortex-M33 and Hazard3 RISC-V). Pico SDK headers stay
#   private: drivers and apps see only embr::hal. C11, firmware only.

set(embr_hal_rp2350_sources
  gpio.c
  pin_route.h
  pwm.c
  quad_timer.c
  spi.c
  system.c
  timebase.c
  uart.c
  usb_pcd.c
)

add_library(embr_hal_rp2350 STATIC ${embr_hal_rp2350_sources})
add_library(embr::hal_rp2350 ALIAS embr_hal_rp2350)

pico_generate_pio_header(embr_hal_rp2350
  ${CMAKE_CURRENT_LIST_DIR}/quadrature_encoder.pio
)

target_link_libraries(embr_hal_rp2350 PUBLIC embr::hal)
embr_target_link_pico_sdk(embr_hal_rp2350
  pico_stdlib
  hardware_clocks
  hardware_dma
  hardware_flash
  hardware_gpio
  hardware_irq
  hardware_pio
  hardware_pwm
  hardware_resets
  hardware_spi
  hardware_sync
  hardware_timer
  hardware_uart
  hardware_watchdog
)

target_compile_features(embr_hal_rp2350 PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_hal_rp2350_sources})
embr_enable_fatal_link_warnings(embr_hal_rp2350)
