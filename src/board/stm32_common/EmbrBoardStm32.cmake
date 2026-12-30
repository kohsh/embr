# The STM32 boards' shared build (src/board/stm32_common): each board's
# CMakeLists.txt is one call.
#
# embr_board_stm32(<board> HAL <hal module> DEVICE <CMSIS device> CHIP <CMSIS chip>)
#   Defines embr_board_<board> (`embr::board_<board>`): the bare board,
#   compiled into the product's executable (embr_board_sources(),
#   cmake/EmbrBoardLibrary.cmake): its board.c (the clock tree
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

  add_library(${target} INTERFACE)
  add_library(embr::board_${board} ALIAS ${target})

  # stm32_board.h stays off the include path: its files include it by its path.
  target_include_directories(${target}
    INTERFACE
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )

  target_link_libraries(${target}
    INTERFACE
      embr::hal
      embr::${arg_HAL}
      CMSIS::STM32::${arg_DEVICE}
      $<$<NOT:$<BOOL:$<TARGET_PROPERTY:EMBR_OWN_LINKER_SCRIPT>>>:CMSIS::STM32::${arg_CHIP}>
      STM32::NoSys
  )

  target_compile_features(${target} INTERFACE c_std_11)
  embr_board_sources(${target} ${strict_sources})
endfunction()
