include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_app_espidf (`embr::boot_app_espidf`): embrBootAppPort_t on
#   ESP-IDF (bootloader_support flash at offsets, the RTC watchdog,
#   esp_restart()), the mailbox in the bootloader's RTC handoff, the info
#   block from flash, and panic recording (links with
#   --wrap=esp_panic_handler). C11, firmware only.

# ==== Sources =================================================================

set(embr_boot_app_espidf_sources
  app_port.c
  include/embr/boot/app/espidf/app_port.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_app_espidf STATIC ${embr_boot_app_espidf_sources})
add_library(embr::boot_app_espidf ALIAS embr_boot_app_espidf)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_app_espidf
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_app_espidf
  PUBLIC
    embr::boot_app
    embr::boot_contract
    "-Wl,--wrap=esp_panic_handler"
    "-Wl,-u,__wrap_esp_panic_handler"
  PRIVATE
    embr::boot_port_espidf
    idf::app_update
    idf::bootloader_support
    idf::spi_flash
    idf::esp_system
    idf::hal
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_app_espidf PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_boot_app_espidf_sources})
