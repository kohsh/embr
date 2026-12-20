# Targets:
# - embr_reference_pico2_board (`embr::reference_pico2_board`): the Raspberry Pi
#   Pico 2 reference board's flash map for Embr Boot (1024 x 4 KB QSPI sectors,
#   256-byte page program, dedicated state sector at 0x10010000, app slot at
#   0x10011000), pure data, shared by firmware and host tests.
# - embr_reference_pico2_bsp (`embr::reference_pico2_bsp`, firmware only): the
#   board's embrBootBsp_t (150 MHz clock, GP22 button, USB; no panel).

# ==== Sources =================================================================

set(embr_reference_pico2_board_sources
  board.c
  include/embr/reference/pico2/board.h
  include/embr/reference/pico2/usb_identity.h
)

# ==== Target Definition =======================================================

add_library(embr_reference_pico2_board STATIC ${embr_reference_pico2_board_sources})
add_library(embr::reference_pico2_board ALIAS embr_reference_pico2_board)

# ==== Include Directories =====================================================

target_include_directories(embr_reference_pico2_board
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_reference_pico2_board
  PUBLIC
    embr::boot_core
    embr::reference_common
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_reference_pico2_board PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_reference_pico2_board)

# ==== Firmware BSP ============================================================

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "rp2350")
  add_library(embr_reference_pico2_bsp STATIC
    bsp.c
    include/embr/reference/pico2/bsp.h
  )
  add_library(embr::reference_pico2_bsp ALIAS embr_reference_pico2_bsp)
  target_link_libraries(embr_reference_pico2_bsp
    PUBLIC
      embr::reference_pico2_board
      embr::boot_port_rp2350
      embr::board_rp2350_pico2
  )
  target_compile_options(embr_reference_pico2_bsp PRIVATE -Os)
  embr_enable_strict_c_warnings_on_sources(bsp.c)
endif()
