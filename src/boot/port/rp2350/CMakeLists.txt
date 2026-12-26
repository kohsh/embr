include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_port_rp2350 (`embr::boot_port_rp2350`): Embr Boot's platform
#   (embrBootHal_t) and minimal RP2350 chip/clock/button/USB CDC runtime,
#   configured by embrBootBsp_t. C11, firmware only.

# ==== Sources =================================================================

set(embr_boot_port_rp2350_sources
  hal.c
  platform.c
  usb_cdc.c
  include/embr/boot/port/rp2350/bsp.h
  include/embr/boot/port/rp2350/hal.h
  include/embr/boot/port/rp2350/platform.h
  include/embr/boot/port/rp2350/types.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_port_rp2350 STATIC ${embr_boot_port_rp2350_sources})
add_library(embr::boot_port_rp2350 ALIAS embr_boot_port_rp2350)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_port_rp2350
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_port_rp2350
  PUBLIC
    embr::boot_core
    embr::boot_contract
  PRIVATE
    embr::hal
)
embr_target_link_pico_sdk(embr_boot_port_rp2350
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

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_port_rp2350 PUBLIC c_std_11)
target_compile_options(embr_boot_port_rp2350 PRIVATE -Os)
embr_enable_strict_c_warnings_on_sources(${embr_boot_port_rp2350_sources})
embr_enable_fatal_link_warnings(embr_boot_port_rp2350)
