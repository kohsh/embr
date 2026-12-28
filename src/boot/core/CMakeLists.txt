include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_core (`embr::boot_core`): the platform-free
#   bootloader: the boot decision and update mode behind a small HAL
#   (bl_hal.h), so the same code runs on the STM32F4 and in the host
#   simulator. C11, no allocation.

# ==== Sources =================================================================

set(embr_boot_core_sources
  bl_boot.c
  bl_session.c
  bl_slot.c
  include/embr/boot/core/bl_boot.h
  include/embr/boot/core/bl_hal.h
  include/embr/boot/core/bl_layout.h
  include/embr/boot/core/bl_session.h
  include/embr/boot/core/bl_slot.h
)

# ==== Options =================================================================

# After a sleep that turned the chip off, the bootloader checks the app's header and body as at
# any start, or only the header (embrBootConfig_t::bWakeHeaderOnly).
set(EMBR_BOOT_WAKE_CHECK "full" CACHE STRING "What Embr Boot checks when the chip wakes from being off")
set_property(CACHE EMBR_BOOT_WAKE_CHECK PROPERTY STRINGS full header)
if(NOT EMBR_BOOT_WAKE_CHECK MATCHES "^(full|header)$")
  message(FATAL_ERROR "EMBR_BOOT_WAKE_CHECK is '${EMBR_BOOT_WAKE_CHECK}', not full or header")
endif()

# ==== Target Definition =======================================================

add_library(embr_boot_core STATIC ${embr_boot_core_sources})
add_library(embr::boot_core ALIAS embr_boot_core)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_core
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_core
  PUBLIC
    embr::boot_contract
    embr::boot_protocol
    embr::boot_image
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_core PUBLIC c_std_11)
if(EMBR_BOOT_WAKE_CHECK STREQUAL "header")
  target_compile_definitions(embr_boot_core PRIVATE EMBR_BOOT_WAKE_HEADER_ONLY)
endif()
embr_enable_strict_c_warnings(embr_boot_core)
