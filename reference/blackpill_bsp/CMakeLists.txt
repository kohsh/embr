# Targets:
# - embr_reference_blackpill_board (`embr::reference_blackpill_board`): the
#   reference board's flash map for Embr Boot, pure data, shared by its
#   firmware and the host simulator in Embr Boot's tests. Embr's own; no
#   product links it.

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
  PUBLIC embr::boot_core
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_reference_blackpill_board PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_reference_blackpill_board)
