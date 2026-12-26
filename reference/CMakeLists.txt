# Embr's own test firmware and data on its reference boards. Used by Embr's
# tests and CI, and the example to copy when porting a board; products never
# link it.

include(${CMAKE_CURRENT_SOURCE_DIR}/common/EmbrReferenceBoard.cmake)
add_subdirectory(common)
add_subdirectory(blackpill_bsp)
add_subdirectory(weact_g474_bsp)
add_subdirectory(pico2_bsp)
add_subdirectory(esp_bsp)

# _embr_ref_define(<var> <header> <macro>)
#   Sets <var> to the value of `#define <macro> <expression>` in <header>, an
#   expression of integer literals (U / UL suffixes allowed), in hex: the
#   board's header is the one place its numbers are written.
function(_embr_ref_define var header macro)
  file(STRINGS "${header}" lines REGEX "^#define[ \t]+${macro}[ \t]")
  list(LENGTH lines count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "${header}: expected one #define ${macro}")
  endif()
  string(REGEX REPLACE "^#define[ \t]+${macro}[ \t]+" "" expr "${lines}")
  string(REGEX REPLACE "([0-9A-Fa-f])[UuLl]+" "\\1" expr "${expr}")
  math(EXPR value "${expr}" OUTPUT_FORMAT HEXADECIMAL)
  set(${var} "${value}" PARENT_SCOPE)
endfunction()

if(EMBR_TARGET STREQUAL "firmware")
  if(EMBR_HAL_BACKEND STREQUAL "stm32g4")
    set(_embr_default_ref_board "stm32g474ce_weact")
  elseif(EMBR_HAL_BACKEND STREQUAL "espidf" AND IDF_TARGET STREQUAL "esp32s3")
    set(_embr_default_ref_board "esp32s3_feather")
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
    "Reference board for reference/boot (stm32f411ce_blackpill, stm32g474ce_weact, rp2350_pico2_arm, rp2350_pico2_riscv, esp32p4_pico, or esp32s3_feather)")

  # The board reference/boot builds for: its BSP target, the define naming it
  # to the sources (EMBR_REF_BOARD_<BOARD>), and, from its header, its board
  # ID and either its app slot and RAM (embr_boot_app_link()) or, on ESP-IDF,
  # its flash size and bootloader offset (the merged flash image).
  string(TOUPPER "EMBR_REF_BOARD_${EMBR_REF_BOARD}" EMBR_REF_BOARD_DEFINE)
  set(_embr_ref_id_macro EMBR_REF_BOARD_ID)
  if(EMBR_REF_BOARD STREQUAL "stm32f411ce_blackpill")
    set(EMBR_REF_BSP_TARGET embr::reference_blackpill_bsp)
    set(_embr_ref_header blackpill_bsp/include/embr/reference/blackpill/board.h)
  elseif(EMBR_REF_BOARD STREQUAL "stm32g474ce_weact")
    set(EMBR_REF_BSP_TARGET embr::reference_weact_g474_bsp)
    set(_embr_ref_header weact_g474_bsp/include/embr/reference/weact_g474/board.h)
  elseif(EMBR_REF_BOARD MATCHES "^rp2350_pico2_(arm|riscv)$")
    string(TOUPPER "${CMAKE_MATCH_1}" _embr_ref_isa)
    set(EMBR_REF_BSP_TARGET embr::reference_pico2_bsp)
    set(_embr_ref_header pico2_bsp/include/embr/reference/pico2/board.h)
    set(_embr_ref_id_macro EMBR_REF_PICO2_${_embr_ref_isa}_BOARD_ID)
  elseif(EMBR_REF_BOARD MATCHES "^(esp32p4)_pico$|^(esp32s3)_feather$")
    set(EMBR_REF_BSP_TARGET embr::reference_${CMAKE_MATCH_1}${CMAKE_MATCH_2}_bsp)
    set(_embr_ref_header esp_bsp/${EMBR_REF_BOARD}/include/embr/reference/esp/board_data.h)
  else()
    message(FATAL_ERROR "Unsupported EMBR_REF_BOARD '${EMBR_REF_BOARD}'")
  endif()
  set(_embr_ref_header "${CMAKE_CURRENT_SOURCE_DIR}/${_embr_ref_header}")
  _embr_ref_define(EMBR_REF_BOARD_ID_HEX "${_embr_ref_header}" ${_embr_ref_id_macro})
  if(EMBR_HAL_BACKEND STREQUAL "espidf")
    _embr_ref_define(_embr_ref_flash_size "${_embr_ref_header}" EMBR_REF_FLASH_SIZE)
    math(EXPR _embr_ref_flash_mb "${_embr_ref_flash_size} / 1048576")
    set(EMBR_REF_ESP_FLASH_SIZE "${_embr_ref_flash_mb}MB")
    _embr_ref_define(EMBR_REF_ESP_BOOTLOADER_OFFSET "${_embr_ref_header}" EMBR_REF_BOOTLOADER_OFFSET)
    # For examples/, beside this folder.
    set(EMBR_REF_ESP_FLASH_SIZE "${EMBR_REF_ESP_FLASH_SIZE}" PARENT_SCOPE)
    set(EMBR_REF_ESP_BOOTLOADER_OFFSET "${EMBR_REF_ESP_BOOTLOADER_OFFSET}" PARENT_SCOPE)
  else()
    foreach(name SLOT_ADDRESS SLOT_SIZE RAM_START RAM_SIZE)
      _embr_ref_define(EMBR_REF_${name} "${_embr_ref_header}" EMBR_REF_${name})
    endforeach()
  endif()

  add_subdirectory(boot)
endif()
