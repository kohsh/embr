include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_board_rp2350_pico2 (`embr::board_rp2350_pico2`):
#   the bare Raspberry Pi Pico 2 (RP2350 ARM Cortex-M33 or Hazard3 RISC-V),
#   compiled into the product's executable (embr_board_sources(),
#   cmake/EmbrBoardLibrary.cmake): Pico SDK runtime & PICOBIN IMAGE_DEF
#   metadata, fault/trap handlers, and 150 MHz clock config. Firmware only.

add_library(embr_board_rp2350_pico2 INTERFACE)
add_library(embr::board_rp2350_pico2 ALIAS embr_board_rp2350_pico2)

target_include_directories(embr_board_rp2350_pico2
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(embr_board_rp2350_pico2
  INTERFACE
    embr::hal
    embr::hal_rp2350
    pico_stdlib_headers
    # The runtime's code, compiled into the program and not into each library
    # on the way there.
    $<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:pico_stdlib>
)

target_compile_features(embr_board_rp2350_pico2 INTERFACE c_std_11)
embr_board_sources(embr_board_rp2350_pico2 board.c faults.c)
