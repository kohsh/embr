# Targets:
# - embr_reference_weact_g474_board (`embr::reference_weact_g474_board`): the
#   STM32G474CE reference board's flash map for Embr Boot (256 x 2 KB dual-bank pages, 8-byte double-word strict ECC),
#   pure data, shared by its firmware and the host simulator in Embr Boot's
#   tests. Embr's own; no product links it.
# - embr_reference_weact_g474_bsp (`embr::reference_weact_g474_bsp`, firmware
#   only): the board's embrBootBsp_t (clocks, PC13 button, USB; no panel).

# ==== Sources =================================================================

set(embr_reference_weact_g474_board_sources
  board.c
  include/embr/reference/weact_g474/board.h
  include/embr/reference/weact_g474/usb_identity.h
)

# ==== Target Definition =======================================================

add_library(embr_reference_weact_g474_board STATIC ${embr_reference_weact_g474_board_sources})
add_library(embr::reference_weact_g474_board ALIAS embr_reference_weact_g474_board)

# ==== Include Directories =====================================================

target_include_directories(embr_reference_weact_g474_board
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_reference_weact_g474_board
  PUBLIC
    embr::boot_core
    embr::reference_common
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_reference_weact_g474_board PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_reference_weact_g474_board)

# ==== Firmware BSP ============================================================

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "stm32g4")
  add_library(embr_reference_weact_g474_bsp STATIC
    bsp.c
    include/embr/reference/weact_g474/bsp.h
  )
  add_library(embr::reference_weact_g474_bsp ALIAS embr_reference_weact_g474_bsp)
  target_link_libraries(embr_reference_weact_g474_bsp
    PUBLIC
      embr::reference_weact_g474_board
      embr::boot_port_stm32g4
  )
  target_compile_options(embr_reference_weact_g474_bsp PRIVATE -Os)
  embr_enable_strict_c_warnings(embr_reference_weact_g474_bsp)
endif()
