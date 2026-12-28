# Only the Pico 2 has a second core that the program starts itself; on the ESP32s the kernel does.
if(NOT EMBR_HAL_BACKEND STREQUAL "rp2350")
  set(EMBR_EXAMPLE_SKIP TRUE)
endif()
set(EMBR_EXAMPLE_LIBRARIES pico_multicore)
if(EMBR_RP2350_ISA STREQUAL "riscv")
  list(APPEND EMBR_EXAMPLE_LIBRARIES hardware_riscv hardware_riscv_platform_timer)
endif()
