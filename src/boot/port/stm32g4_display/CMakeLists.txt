include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_port_stm32g4_display (`embr::boot_port_stm32g4_display`):
#   a bootloader's status screen on an ST7789 panel, drawn in 16-row bands
#   with a 5x7 font. Opt-in: a bootloader that doesn't link it carries no
#   display code and no band buffer. C11, firmware only.

# ==== Sources =================================================================

set(embr_boot_port_stm32g4_display_sources
  display.c
  include/embr/boot/port/stm32g4_display/display.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_port_stm32g4_display STATIC ${embr_boot_port_stm32g4_display_sources})
add_library(embr::boot_port_stm32g4_display ALIAS embr_boot_port_stm32g4_display)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_port_stm32g4_display
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_port_stm32g4_display
  PUBLIC embr::lite_stm32g4
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_port_stm32g4_display PUBLIC c_std_11)
target_compile_options(embr_boot_port_stm32g4_display PRIVATE -Os)
embr_enable_strict_c_warnings(embr_boot_port_stm32g4_display)
