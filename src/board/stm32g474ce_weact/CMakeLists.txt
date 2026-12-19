include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_stm32g474ce_weact (`embr::board_stm32g474ce_weact`):
#   the bare WeAct STM32G474CE board, as objects linked into the product's
#   executable: fault handlers, newlib's system calls and heap, and the clock
#   tree; with the start-up file and (for an executable without its own) the
#   linker script from stm32-cmake. Firmware only.

set(embr_board_weact_g474_strict_sources
  board.c
  faults.c
)

add_library(embr_board_stm32g474ce_weact OBJECT
  ${embr_board_weact_g474_strict_sources}
  syscalls.c
  sysmem.c
  include/embr/board/stm32g474ce_weact/board.h
)
add_library(embr::board_stm32g474ce_weact ALIAS embr_board_stm32g474ce_weact)

target_include_directories(embr_board_stm32g474ce_weact
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(embr_board_stm32g474ce_weact
  PUBLIC
    embr::hal
  PRIVATE
    embr::hal_stm32g4
  INTERFACE
    CMSIS::STM32::G474xx
    $<$<NOT:$<BOOL:$<TARGET_PROPERTY:EMBR_OWN_LINKER_SCRIPT>>>:CMSIS::STM32::G474CE>
    STM32::NoSys
)

target_compile_features(embr_board_stm32g474ce_weact PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_board_weact_g474_strict_sources})
