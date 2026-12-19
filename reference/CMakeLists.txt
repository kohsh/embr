# Embr's own test firmware and data on its reference board, the STM32F411CE
# Black Pill. Used by Embr's tests and CI, and the example to copy when
# porting a board; products never link it.

add_subdirectory(blackpill_bsp)
add_subdirectory(weact_g474_bsp)
if(EMBR_TARGET STREQUAL "firmware")
  if(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    set(_embr_default_ref_board "stm32g474ce_weact")
  else()
    set(_embr_default_ref_board "stm32f411ce_blackpill")
  endif()
  set(EMBR_REF_BOARD "${_embr_default_ref_board}" CACHE STRING
    "Reference board for reference/boot (stm32f411ce_blackpill or stm32g474ce_weact)")
  if(NOT EMBR_REF_BOARD MATCHES "^(stm32f411ce_blackpill|stm32g474ce_weact)$")
    message(FATAL_ERROR "Unsupported EMBR_REF_BOARD '${EMBR_REF_BOARD}'")
  endif()
  add_subdirectory(boot)
endif()
