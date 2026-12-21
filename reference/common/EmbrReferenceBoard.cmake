# embr_reference_board(<name>
#   NAMESPACE <dir>     # include/embr/reference/<dir>/ holds board.h, bsp.h and
#                       # usb_identity.h
#   BACKEND <backend>   # the EMBR_HAL_BACKEND that builds the firmware BSP
#   PORT <target>       # the Embr Boot port the BSP implements
#   [DATA_DIR <dir>]    # a per-board directory adding its own include/ (one
#                       # package's sources serving several boards)
#   [BSP_LINKS <target>...])
#
# Every reference board's two targets, defined one way:
# - embr_reference_<name>_board (`embr::reference_<name>_board`): the board's
#   Embr Boot layout from board.c, pure data, for its firmware and the host
#   simulator in Embr Boot's tests.
# - embr_reference_<name>_bsp (`embr::reference_<name>_bsp`, firmware on
#   <backend> only): the board's embrBootBsp_t from bsp.c.
# Embr's own; no product links them.
include_guard(GLOBAL)

function(embr_reference_board name)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "NAMESPACE;BACKEND;PORT;DATA_DIR" "BSP_LINKS")
  set(headers "${CMAKE_CURRENT_SOURCE_DIR}/include/embr/reference/${arg_NAMESPACE}")
  set(include_dirs "${CMAKE_CURRENT_SOURCE_DIR}/include")
  if(arg_DATA_DIR)
    list(APPEND include_dirs "${CMAKE_CURRENT_SOURCE_DIR}/${arg_DATA_DIR}/include")
  endif()

  set(board_target embr_reference_${name}_board)
  add_library(${board_target} STATIC
    board.c
    ${headers}/board.h
    ${headers}/usb_identity.h
  )
  add_library(embr::reference_${name}_board ALIAS ${board_target})
  target_include_directories(${board_target} PUBLIC ${include_dirs})
  target_link_libraries(${board_target}
    PUBLIC
      embr::boot_core
      embr::reference_common
  )
  target_compile_features(${board_target} PUBLIC c_std_11)
  embr_enable_strict_c_warnings(${board_target})

  if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL arg_BACKEND)
    set(bsp_target embr_reference_${name}_bsp)
    add_library(${bsp_target} STATIC bsp.c ${headers}/bsp.h)
    add_library(embr::reference_${name}_bsp ALIAS ${bsp_target})
    target_link_libraries(${bsp_target}
      PUBLIC
        ${board_target}
        ${arg_PORT}
        ${arg_BSP_LINKS}
    )
    target_compile_options(${bsp_target} PRIVATE -Os)
    # On the sources, not the target: an SDK's INTERFACE libraries (pico-sdk,
    # ESP-IDF) compile their own sources into it, which stay unflagged.
    embr_enable_strict_c_warnings_on_sources(bsp.c)
  endif()
endfunction()
