include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_app_rp2350 (`embr::boot_app_rp2350`): embrBootAppPort_t on
#   Pico SDK hardware_flash (SRAM-resident 256-byte page programming) and
#   hardware_watchdog. C11, firmware only.

# ==== Sources =================================================================

set(embr_boot_app_rp2350_sources
  app_port.c
  include/embr/boot/app/rp2350/app_port.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_app_rp2350 STATIC ${embr_boot_app_rp2350_sources})
add_library(embr::boot_app_rp2350 ALIAS embr_boot_app_rp2350)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_app_rp2350
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_app_rp2350
  PUBLIC
    embr::boot_app
)
embr_target_link_pico_sdk(embr_boot_app_rp2350
  pico_stdlib
  hardware_flash
  hardware_sync
  hardware_watchdog
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_app_rp2350 PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_boot_app_rp2350_sources})
embr_enable_fatal_link_warnings(embr_boot_app_rp2350)
