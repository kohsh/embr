include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_stm32f411ce_blackpill (`embr::board_stm32f411ce_blackpill`):
#   the bare board, as objects linked into the product's executable: the
#   fault handlers, newlib's system calls and heap, and the clock tree; with
#   the start-up file and (for an executable without its own) the linker
#   script from stm32-cmake. Firmware only.

set(embr_board_blackpill_strict_sources
  board.c
  faults.c
)

add_library(embr_board_stm32f411ce_blackpill OBJECT
  ${embr_board_blackpill_strict_sources}
  syscalls.c
  sysmem.c
  include/embr/board/stm32f411ce_blackpill/board.h
)
add_library(embr::board_stm32f411ce_blackpill ALIAS embr_board_stm32f411ce_blackpill)

target_include_directories(embr_board_stm32f411ce_blackpill
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# The start-up file and system_stm32f4xx.c come as interface sources: they
# compile once, in the executable that links the board. stm32-cmake's default
# linker script (flash from 0x08000000) comes with CMSIS::STM32::F411CE,
# unless the executable sets EMBR_OWN_LINKER_SCRIPT (an Embr Boot app,
# cmake/EmbrBootApp.cmake).
target_link_libraries(embr_board_stm32f411ce_blackpill
  PUBLIC
    embr::hal
  PRIVATE
    embr::hal_stm32f4
  INTERFACE
    CMSIS::STM32::F411xE
    $<$<NOT:$<BOOL:$<TARGET_PROPERTY:EMBR_OWN_LINKER_SCRIPT>>>:CMSIS::STM32::F411CE>
    STM32::NoSys
)

target_compile_features(embr_board_stm32f411ce_blackpill PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_board_blackpill_strict_sources})
