include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_boot_app_stm32g4 (`embr::boot_app_stm32g4`): the STM32G4 port of
#   embr::boot_app, on the lite HAL's register code (8-byte double-word flash
#   program). Firmware only.

# ==== Sources =================================================================

set(embr_boot_app_stm32g4_sources
  app_port.c
  include/embr/boot/app/stm32g4/app_port.h
)

# ==== Target Definition =======================================================

add_library(embr_boot_app_stm32g4 STATIC ${embr_boot_app_stm32g4_sources})
add_library(embr::boot_app_stm32g4 ALIAS embr_boot_app_stm32g4)

# ==== Include Directories =====================================================

target_include_directories(embr_boot_app_stm32g4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_boot_app_stm32g4
  PUBLIC embr::boot_app
  PRIVATE embr::lite_stm32g4
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_boot_app_stm32g4 PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_boot_app_stm32g4)
