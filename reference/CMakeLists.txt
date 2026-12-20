# Embr's own test firmware and data on its reference board, the STM32F411CE
# Black Pill. Used by Embr's tests and CI, and the example to copy when
# porting a board; products never link it.

add_subdirectory(blackpill_bsp)
add_subdirectory(weact_g474_bsp)
add_subdirectory(pico2_bsp)
add_subdirectory(esp32p4_bsp)
if(EMBR_TARGET STREQUAL "firmware")
  if(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    set(_embr_default_ref_board "stm32g474ce_weact")
  elseif(EMBR_HAL_BACKEND STREQUAL "espidf")
    set(_embr_default_ref_board "esp32p4_pico")
  elseif(EMBR_HAL_BACKEND STREQUAL "rp2350")
    if(EMBR_RP2350_ISA STREQUAL "riscv")
      set(_embr_default_ref_board "rp2350_pico2_riscv")
    else()
      set(_embr_default_ref_board "rp2350_pico2_arm")
    endif()
  else()
    set(_embr_default_ref_board "stm32f411ce_blackpill")
  endif()
  set(EMBR_REF_BOARD "${_embr_default_ref_board}" CACHE STRING
    "Reference board for reference/boot (stm32f411ce_blackpill, stm32g474ce_weact, rp2350_pico2_arm, rp2350_pico2_riscv, or esp32p4_pico)")
  if(NOT EMBR_REF_BOARD MATCHES "^(stm32f411ce_blackpill|stm32g474ce_weact|rp2350_pico2_arm|rp2350_pico2_riscv|esp32p4_pico)$")
    message(FATAL_ERROR "Unsupported EMBR_REF_BOARD '${EMBR_REF_BOARD}'")
  endif()
  add_subdirectory(boot)
endif()
