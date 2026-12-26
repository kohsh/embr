include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_port_rp2350_display (`embr::boot_port_rp2350_display`): the
#   opt-in status screen on an ST7789 panel for Embr Boot's RP2350 port. C11,
#   firmware only.

# ==== Sources =================================================================

set(embr_boot_port_rp2350_display_sources
  display.c
  lcd_rp2350.c
  include/embr/boot/port/rp2350_display/display.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_port_rp2350_display STATIC ${embr_boot_port_rp2350_display_sources})
add_library(embr::boot_port_rp2350_display ALIAS embr_boot_port_rp2350_display)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_port_rp2350_display
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_port_rp2350_display
  PUBLIC
    embr::boot_port_rp2350
)
embr_target_link_pico_sdk(embr_boot_port_rp2350_display
  pico_stdlib
  hardware_gpio
  hardware_pwm
  hardware_spi
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_port_rp2350_display PUBLIC c_std_11)
target_compile_options(embr_boot_port_rp2350_display PRIVATE -Os)
embr_enable_strict_c_warnings_on_sources(${embr_boot_port_rp2350_display_sources})
embr_enable_fatal_link_warnings(embr_boot_port_rp2350_display)
