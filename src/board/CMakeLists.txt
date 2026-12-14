# The bare boards: start-up, linker script, fault handlers, system calls and
# clock tree, with no product pins. Firmware only.

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "stm32f4")
  add_subdirectory(stm32f411ce_blackpill)
endif()
