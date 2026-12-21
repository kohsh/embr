include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_lite_stm32g4 (`embr::lite_stm32g4`): the lite HAL on the STM32G4's
#   registers through CMSIS: pins, the chip (reset causes, UID, CRC unit,
#   watchdog, option bytes, jumps), clocks (170 MHz PLL + HSI48/CRS), dual-bank
#   64-bit ECC flash, a button, RM0440 PMA USB CDC and an ST7789 panel.
#   C11, firmware only; the board passes every pin and clock.

# ==== Sources =================================================================

set(embr_lite_stm32g4_sources
  button.c
  chip.c
  clock.c
  flash.c
  lcd.c
  pin.c
  usb_cdc.c
  include/embr/lite/stm32g4/button.h
  include/embr/lite/stm32g4/chip.h
  include/embr/lite/stm32g4/clock.h
  include/embr/lite/stm32g4/flash.h
  include/embr/lite/stm32g4/lcd.h
  include/embr/lite/stm32g4/pin.h
  include/embr/lite/stm32g4/types.h
  include/embr/lite/stm32g4/usb_cdc.h
)

# ==== Target Definition =======================================================

add_library(embr_lite_stm32g4 STATIC ${embr_lite_stm32g4_sources})
add_library(embr::lite_stm32g4 ALIAS embr_lite_stm32g4)

# The newlib I/O stubs go into each executable: an archive member would come
# too late for libc's references.
target_sources(embr_lite_stm32g4
  INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/syscalls.c)

# ==== Include Directories =====================================================

target_include_directories(embr_lite_stm32g4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_lite_stm32g4
  PUBLIC
    CMSIS::STM32::G4
    STM32::${EMBR_STM32_DEVICE}
  PRIVATE
    embr::hal
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_lite_stm32g4 PUBLIC c_std_11)
target_compile_options(embr_lite_stm32g4 PRIVATE -Os)
embr_enable_strict_c_warnings(embr_lite_stm32g4)
