cmake_minimum_required(VERSION 3.21)

# ==== Embr ====================================================================

# Fetched first: it knows each board's compiler, which project() needs to be told.
include(FetchContent)
FetchContent_Declare(
  embr
  GIT_REPOSITORY https://github.com/kohsh/embr.git
  GIT_TAG        v4.4.1
  SOURCE_SUBDIR  not-yet # Added below, after project()
)
FetchContent_MakeAvailable(embr)
include(${embr_SOURCE_DIR}/cmake/EmbrProject.cmake)

set(BOARD "computer" CACHE STRING "What to build for; CMakePresets.json has them all")
embr_select_board(${BOARD})

# ==== Project =================================================================

project(my_product LANGUAGES ${EMBR_LANGUAGES})
embr_configure_board()

# What it uses of Embr; that brings what it needs itself.
set(EMBR_MODULES os hal)
if(BOARD STREQUAL "computer")
  list(APPEND EMBR_MODULES os_host)
elseif(BOARD MATCHES "^esp32")
  list(APPEND EMBR_MODULES os_espidf hal_espidf)
else()
  list(APPEND EMBR_MODULES os_freertos ${_embr_board_module})
endif()
add_subdirectory(${embr_SOURCE_DIR} ${embr_BINARY_DIR})

# ==== The Program =============================================================

string(REGEX REPLACE "^rp2350_pico2_.*" "rp2350_pico2" _board_file "${BOARD}")
embr_add_program(my_product
  SOURCES
    src/main.c
    src/app.c
    src/board/${_board_file}.c
)
target_include_directories(my_product PRIVATE src)
target_compile_features(my_product PRIVATE c_std_11)

if(BOARD STREQUAL "computer")
  enable_testing()
  add_test(NAME it_reports COMMAND my_product 2) # Ends after two reports
  set_tests_properties(it_reports PROPERTIES PASS_REGULAR_EXPRESSION "average 2[0-9]" TIMEOUT 20)
endif()
