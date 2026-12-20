include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_port_espidf (`embr::boot_port_espidf`): Embr Boot's platform
#   (embrBootHal_t), chip/clock/button primitives, USB CDC on the DWC2 OTG
#   controller, and the bootloader-to-app handoff, for ESP-IDF apps (the
#   update-mode app and test apps), configured by embrBootBsp_t. C11.
#
# ESP-IDF's 2nd-stage bootloader builds platform.c and hal.c itself, with the
# boot decision (idf/bootloader_components/main): see cmake/EmbrEspIdf.cmake.

# ==== Sources =================================================================

set(embr_boot_port_espidf_sources
  hal.c
  platform.c
  usb_cdc.c
  include/embr/boot/port/espidf/bsp.h
  include/embr/boot/port/espidf/hal.h
  include/embr/boot/port/espidf/handoff.h
  include/embr/boot/port/espidf/platform.h
  include/embr/boot/port/espidf/types.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_port_espidf STATIC ${embr_boot_port_espidf_sources})
add_library(embr::boot_port_espidf ALIAS embr_boot_port_espidf)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_port_espidf
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_port_espidf
  PUBLIC
    embr::boot_core
    embr::boot_contract
  PRIVATE
    embr::lite_dwc2
    idf::bootloader_support
    idf::spi_flash
    idf::esp_hw_support
    idf::esp_rom
    idf::esp_system
    idf::esp_timer
    idf::freertos
    idf::hal
    idf::soc
    idf::usb
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_port_espidf PUBLIC c_std_11)
target_compile_options(embr_boot_port_espidf PRIVATE -Os)
embr_enable_strict_c_warnings_on_sources(${embr_boot_port_espidf_sources})
