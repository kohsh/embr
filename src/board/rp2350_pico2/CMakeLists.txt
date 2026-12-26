include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_rp2350_pico2 (`embr::board_rp2350_pico2`):
#   the bare Raspberry Pi Pico 2 (RP2350 ARM Cortex-M33 or Hazard3 RISC-V),
#   as objects linked into the product's executable: Pico SDK runtime &
#   PICOBIN IMAGE_DEF metadata, fault/trap handlers, and 150 MHz clock config.
#   Firmware only.

set(embr_board_rp2350_pico2_sources
  board.c
  faults.c
)

add_library(embr_board_rp2350_pico2 OBJECT
  ${embr_board_rp2350_pico2_sources}
  include/embr/board/rp2350_pico2/board.h
)
add_library(embr::board_rp2350_pico2 ALIAS embr_board_rp2350_pico2)

target_include_directories(embr_board_rp2350_pico2
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(embr_board_rp2350_pico2
  PUBLIC
    embr::hal
  PRIVATE
    embr::hal_rp2350
  INTERFACE
    pico_stdlib_headers
    # The runtime's code, compiled into the program and not into each library
    # on the way there.
    $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:pico_stdlib>
)

target_compile_features(embr_board_rp2350_pico2 PUBLIC c_std_11)
embr_enable_strict_c_warnings_on_sources(${embr_board_rp2350_pico2_sources})
