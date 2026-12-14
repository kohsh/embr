include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_app_stm32f4 (`embr::boot_app_stm32f4`): the STM32F4 port of
#   embr::boot_app, on the lite HAL's register code. Firmware only.

# ==== Sources =================================================================

set(embr_boot_app_stm32f4_sources
  app_port.c
  include/embr/boot/app/stm32f4/app_port.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_app_stm32f4 STATIC ${embr_boot_app_stm32f4_sources})
add_library(embr::boot_app_stm32f4 ALIAS embr_boot_app_stm32f4)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_app_stm32f4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_app_stm32f4
  PUBLIC embr::boot_app
  PRIVATE embr::lite_stm32f4
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_app_stm32f4 PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_boot_app_stm32f4)
