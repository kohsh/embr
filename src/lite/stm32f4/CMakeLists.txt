include(${CMAKE_CURRENT_LIST_DIR}/module.cmake)

# Targets:
# - embr_lite_stm32f4 (`embr::lite_stm32f4`): the lite HAL on the STM32F4's
#   registers through CMSIS: pins, the chip (reset causes, UID, CRC unit,
#   watchdog, option bytes, jumps), clocks, flash, a button, USB CDC and an
#   ST7789 panel. C11, firmware only; the board passes every pin and clock.

# ==== Sources =================================================================

set(embr_lite_stm32f4_sources
  button.c
  chip.c
  clock.c
  flash.c
  lcd.c
  pin.c
  usb_cdc.c
  include/embr/lite/stm32f4/button.h
  include/embr/lite/stm32f4/chip.h
  include/embr/lite/stm32f4/clock.h
  include/embr/lite/stm32f4/flash.h
  include/embr/lite/stm32f4/lcd.h
  include/embr/lite/stm32f4/pin.h
  include/embr/lite/stm32f4/types.h
  include/embr/lite/stm32f4/usb_cdc.h
)

# ==== Target Definition =======================================================

add_library(embr_lite_stm32f4 STATIC ${embr_lite_stm32f4_sources})
add_library(embr::lite_stm32f4 ALIAS embr_lite_stm32f4)

# The newlib I/O stubs go into each executable: an archive member would come
# too late for libc's references.
target_sources(embr_lite_stm32f4
  INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/syscalls.c)

# ==== Include Directories =====================================================

target_include_directories(embr_lite_stm32f4
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ==== Link Libraries ==========================================================

target_link_libraries(embr_lite_stm32f4
  PUBLIC
    CMSIS::STM32::F4
    STM32::${EMBR_STM32_DEVICE}
  PRIVATE
    embr::lite_dwc2
)

# ==== Compile Features & Options ==============================================

target_compile_features(embr_lite_stm32f4 PUBLIC c_std_11)
target_compile_options(embr_lite_stm32f4 PRIVATE -Os)
embr_enable_strict_c_warnings(embr_lite_stm32f4)
