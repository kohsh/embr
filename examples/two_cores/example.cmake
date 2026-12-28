# Only the Pico 2 has a second core that the program starts itself; on the ESP32s the kernel does.
if(NOT EMBR_HAL_BACKEND STREQUAL "rp2350" OR EMBR_RP2350_ISA STREQUAL "riscv")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES pico_multicore)
