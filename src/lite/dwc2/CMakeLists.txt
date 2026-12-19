include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_lite_dwc2 (`embr::lite_dwc2`): shared register-level Synopsys DWC2
#   USB OTG device driver (both embrHalUsbPcdOps_t adapter and minimal
#   polling/ISR CDC-ACM transport). C11, host (for unit tests) and firmware.

# ==== Sources =================================================================

set(embr_lite_dwc2_sources
  dwc2.c
  dwc2_cdc.c
  include/embr/lite/dwc2/dwc2.h
)

# ==== Target Definition =======================================================

add_library(embr_lite_dwc2 STATIC ${embr_lite_dwc2_sources})
add_library(embr::lite_dwc2 ALIAS embr_lite_dwc2)

# ==== Include Directories =====================================================

target_include_directories(embr_lite_dwc2
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_lite_dwc2
  PUBLIC
    embr::hal
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_lite_dwc2 PUBLIC c_std_11)
if(EMBR_TARGET STREQUAL "firmware")
  target_compile_options(embr_lite_dwc2 PRIVATE -Os)
endif()
embr_enable_strict_c_warnings(embr_lite_dwc2)
