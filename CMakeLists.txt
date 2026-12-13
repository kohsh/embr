cmake_minimum_required(VERSION 3.21)

# Embr (embedded reuse): firmware building blocks and the host tooling to
# build, test and emulate them, consumed by products through FetchContent.
# Every module is versioned on its own (cmake/EmbrModule.cmake); the
# repository's version is the set released together.

# ==== Options & Cache Variables ===============================================

set(EMBR_TARGET "host" CACHE STRING "Build target toolchain (host or firmware)")
set_property(CACHE EMBR_TARGET PROPERTY STRINGS "host" "firmware")
if(NOT EMBR_TARGET MATCHES "^(host|firmware)$")
  message(FATAL_ERROR "EMBR_TARGET must be 'host' or 'firmware' (got '${EMBR_TARGET}').")
endif()
if(EMBR_TARGET STREQUAL "firmware")
  message(FATAL_ERROR "EMBR_TARGET=firmware is not supported yet: the firmware build comes with the reference board's firmware")
endif()

# Embr's own builds turn everything on; a consumer opts in.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_embr_top_level ON)
else()
  set(_embr_top_level OFF)
endif()
option(EMBR_WITH_BOOT "Embr Boot: the bootloader's modules, Monocypher and the update tools" ${_embr_top_level})
option(EMBR_BUILD_TESTS "Every module's unit tests" ${_embr_top_level})

# ==== Project =================================================================

project(
  embr
  VERSION 0.1.0
  DESCRIPTION "Embedded reuse: firmware modules and their host tooling"
  HOMEPAGE_URL "https://github.com/kohsh/embr"
  LANGUAGES C CXX
)

if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
  string(APPEND CMAKE_C_FLAGS " /MP")
  string(APPEND CMAKE_CXX_FLAGS " /MP")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(EmbrWarnings)
include(EmbrModule)
include(EmbrHostDeps)

if(EMBR_BUILD_TESTS AND EMBR_TARGET STREQUAL "host")
  enable_testing()
  include(GoogleTest)
  embr_fetch_googletest()
endif()

# ==== Subdirectories ==========================================================

add_subdirectory(src)
if(_embr_top_level AND EMBR_WITH_BOOT)
  add_subdirectory(reference)
endif()

embr_check_modules()
