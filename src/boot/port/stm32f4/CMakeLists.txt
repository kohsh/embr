include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_port_stm32f4 (`embr::boot_port_stm32f4`): Embr Boot's
#   platform (embrBootHal_t) on embr::lite_stm32f4, configured by the
#   board's embrBootBsp_t. C11, firmware only.

# ==== Sources =================================================================

set(embr_boot_port_stm32f4_sources
  hal.c
  include/embr/boot/port/stm32f4/bsp.h
  include/embr/boot/port/stm32f4/hal.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_port_stm32f4 STATIC ${embr_boot_port_stm32f4_sources})
add_library(embr::boot_port_stm32f4 ALIAS embr_boot_port_stm32f4)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_port_stm32f4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_port_stm32f4
  PUBLIC
    embr::boot_core
    embr::boot_contract
    embr::lite_stm32f4
  PRIVATE
    embr::hal
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_port_stm32f4 PUBLIC c_std_11)
target_compile_options(embr_boot_port_stm32f4 PRIVATE -Os)
embr_enable_strict_c_warnings(embr_boot_port_stm32f4)
