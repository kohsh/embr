include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_codec (`embr::codec`): COBS byte stuffing, CRC-16/CCITT-FALSE and the
#   frame layer on both, for serial links. C11, no allocation; host and firmware.

# ==== Sources =================================================================

set(embr_codec_sources
  cobs.c
  crc16.c
  frame.c
  include/embr/codec/cobs.h
  include/embr/codec/crc16.h
  include/embr/codec/frame.h
)

# ==== Target Definition =======================================================

add_library(embr_codec STATIC ${embr_codec_sources})
add_library(embr::codec ALIAS embr_codec)

# ==== Include Directories =====================================================

target_include_directories(embr_codec
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_codec PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_codec)

# ==== Tests ===================================================================

if((EMBR_BUILD_TESTS OR EMBR_BUILD_FUZZERS) AND EMBR_TARGET STREQUAL "host")
  if(EMBR_BUILD_TESTS)
    add_subdirectory(tests)
  endif()
  add_subdirectory(fuzz)
endif()
