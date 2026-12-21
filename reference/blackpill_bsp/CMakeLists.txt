# Targets:
# - embr_reference_blackpill_board (`embr::reference_blackpill_board`): the
#   STM32F411CE reference board's flash map for Embr Boot (8 sectors of 16 to 128 KB),
#   pure data, shared by its firmware and the host simulator in Embr Boot's
#   tests. Embr's own; no product links it.
# - embr_reference_blackpill_bsp (`embr::reference_blackpill_bsp`, firmware
#   only): the board's embrBootBsp_t (clocks, KEY button, USB; no panel).

# ==== Sources =================================================================

set(embr_reference_blackpill_board_sources
  board.c
  include/embr/reference/blackpill/board.h
  include/embr/reference/blackpill/usb_identity.h
)

# ==== Target Definition =======================================================

add_library(embr_reference_blackpill_board STATIC ${embr_reference_blackpill_board_sources})
add_library(embr::reference_blackpill_board ALIAS embr_reference_blackpill_board)

# ==== Include Directories =====================================================

target_include_directories(embr_reference_blackpill_board
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_reference_blackpill_board
  PUBLIC
    embr::boot_core
    embr::reference_common
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_reference_blackpill_board PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_reference_blackpill_board)

# ==== Firmware BSP ============================================================

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "stm32f4")
  add_library(embr_reference_blackpill_bsp STATIC
    bsp.c
    include/embr/reference/blackpill/bsp.h
  )
  add_library(embr::reference_blackpill_bsp ALIAS embr_reference_blackpill_bsp)
  target_link_libraries(embr_reference_blackpill_bsp
    PUBLIC
      embr::reference_blackpill_board
      embr::boot_port_stm32f4
  )
  target_compile_options(embr_reference_blackpill_bsp PRIVATE -Os)
  embr_enable_strict_c_warnings(embr_reference_blackpill_bsp)
endif()
