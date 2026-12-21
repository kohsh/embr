# Targets:
# - embr_reference_common (`embr::reference_common`): what every reference
#   board's support package shares, headers only: the flash-map checks and
#   sector table helper, the USB identity's common strings, and the test
#   signing key. Embr's own; no product links it.

# ==== Target Definition =======================================================

add_library(embr_reference_common INTERFACE)
add_library(embr::reference_common ALIAS embr_reference_common)

# ==== Include Directories =====================================================

target_include_directories(embr_reference_common
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_reference_common
  INTERFACE embr::boot_core
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_reference_common INTERFACE c_std_11)
