# The STM32 boards' shared build (src/board/stm32_common): each board's
# CMakeLists.txt is one call.
#
# embr_board_stm32(<board> HAL <hal module> DEVICE <CMSIS device> CHIP <CMSIS chip>)
#   Defines embr_board_<board> (`embr::board_<board>`): the bare board, as
#   objects linked into the product's executable: its board.c (the clock tree
#   and the fault hook's setter) and this directory's fault handlers and
#   newlib system calls and heap; with the start-up file and (for an
#   executable without its own) the linker script from stm32-cmake.
#
#   The start-up file and system_stm32<x>xx.c come as interface sources: they
#   compile once, in the executable that links the board. stm32-cmake's
#   default linker script (flash from 0x08000000) comes with
#   CMSIS::STM32::<CHIP>, unless the executable sets EMBR_OWN_LINKER_SCRIPT
#   (an Embr Boot app, cmake/EmbrBootApp.cmake).

set(_EMBR_BOARD_STM32_COMMON_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(embr_board_stm32 board)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "HAL;DEVICE;CHIP" "")
  set(target embr_board_${board})
  set(common "${_EMBR_BOARD_STM32_COMMON_DIR}")
  set(strict_sources
    board.c
    "${common}/faults.c"
    "${common}/syscalls.c"
    "${common}/sysmem.c"
  )

  add_library(${target} OBJECT
    ${strict_sources}
    "${common}/stm32_board.h"
    include/embr/board/${board}/board.h
  )
  add_library(embr::board_${board} ALIAS ${target})

  target_include_directories(${target}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
      "${common}"
  )

  target_link_libraries(${target}
    PUBLIC
      embr::hal
    PRIVATE
      embr::${arg_HAL}
    INTERFACE
      CMSIS::STM32::${arg_DEVICE}
      $<$<NOT:$<BOOL:$<TARGET_PROPERTY:EMBR_OWN_LINKER_SCRIPT>>>:CMSIS::STM32::${arg_CHIP}>
      STM32::NoSys
  )

  target_compile_features(${target} PUBLIC c_std_11)
  embr_enable_strict_c_warnings_on_sources(${strict_sources})
endfunction()
