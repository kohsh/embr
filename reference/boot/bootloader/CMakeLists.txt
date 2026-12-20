# Targets:
# - embr_reference_bootloader (executable, .elf/.bin/.hex): Embr Boot on the
#   reference board, without a screen, trusting the test signing key.

# ==== Version & Info Block ====================================================

set(EMBR_REF_BL_VERSION_MAJOR 0)
set(EMBR_REF_BL_VERSION_MINOR 1)
set(EMBR_REF_BL_VERSION_PATCH 0)

option(EMBR_REF_BL_REQUIRE_BOR
  "The reference bootloader refuses writes unless BOR is at level 3" ON)

# The info block's CRC-32/MPEG-2 over its first seven words, computed here so
# the block is a constant in flash.
function(_embr_crc32_mpeg2_words out_var)
  set(crc 4294967295)
  foreach(word IN LISTS ARGN)
    math(EXPR crc "${crc} ^ ${word}")
    foreach(bit RANGE 31)
      math(EXPR top "${crc} & 2147483648")
      math(EXPR crc "(${crc} << 1) & 4294967295")
      if(top)
        math(EXPR crc "${crc} ^ 79764919")
      endif()
    endforeach()
  endforeach()
  math(EXPR crc "${crc}" OUTPUT_FORMAT HEXADECIMAL)
  set(${out_var} "${crc}" PARENT_SCOPE)
endfunction()

if(EMBR_REF_BOARD STREQUAL "stm32g474ce_weact")
  set(_embr_ref_board_id_hex 0x04740E01)
  set(_embr_ref_bsp_target embr::reference_weact_g474_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32G474CE_WEACT)
elseif(EMBR_REF_BOARD STREQUAL "rp2350_pico2_arm")
  set(_embr_ref_board_id_hex 0x23500E01)
  set(_embr_ref_bsp_target embr::reference_pico2_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_RP2350_PICO2_ARM)
elseif(EMBR_REF_BOARD STREQUAL "esp32p4_pico")
  set(_embr_ref_board_id_hex 0xE5329401)
  set(_embr_ref_bsp_target embr::reference_esp32p4_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_ESP32P4_PICO)
  set(_embr_ref_esp_bootloader_offset 0x2000)
  set(_embr_ref_esp_flash_size 16MB)
elseif(EMBR_REF_BOARD STREQUAL "esp32s3_feather")
  set(_embr_ref_board_id_hex 0xE5325301)
  set(_embr_ref_bsp_target embr::reference_esp32s3_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_ESP32S3_FEATHER)
  set(_embr_ref_esp_bootloader_offset 0x0)
  set(_embr_ref_esp_flash_size 4MB)
elseif(EMBR_REF_BOARD STREQUAL "rp2350_pico2_riscv")
  set(_embr_ref_board_id_hex 0x23500E02)
  set(_embr_ref_bsp_target embr::reference_pico2_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_RP2350_PICO2_RISCV)
else()
  set(_embr_ref_board_id_hex 0x0F411E01)
  set(_embr_ref_bsp_target embr::reference_blackpill_bsp)
  set(_embr_ref_board_def EMBR_REF_BOARD_STM32F411CE_BLACKPILL)
endif()

math(EXPR _embr_ref_bl_version
  "(${EMBR_REF_BL_VERSION_MAJOR} << 24) | (${EMBR_REF_BL_VERSION_MINOR} << 16) | ${EMBR_REF_BL_VERSION_PATCH}"
  OUTPUT_FORMAT HEXADECIMAL)
# magic "EMBL", version, protocol 1.0, capabilities, board ID, reserved x2
_embr_crc32_mpeg2_words(_embr_ref_bl_info_crc
  0x4C424D45 ${_embr_ref_bl_version} 0x00010000 0x2B ${_embr_ref_board_id_hex} 0 0)

# ==== Target Definition =======================================================

if(EMBR_HAL_BACKEND STREQUAL "espidf")
  # Update mode is the ESP-IDF `factory` app; the boot decision runs in
  # ESP-IDF's 2nd-stage bootloader (src/boot/port/espidf/idf).
  add_executable(embr_reference_bootloader main_espidf.c)
  target_link_libraries(embr_reference_bootloader PRIVATE ${_embr_ref_bsp_target})
  embr_espidf_add_app(embr_reference_bootloader)
  target_compile_definitions(embr_reference_bootloader
    PRIVATE
      ${_embr_ref_board_def}
      EMBR_REF_BL_VERSION=${_embr_ref_bl_version}U
  )
  target_compile_options(embr_reference_bootloader PRIVATE -Os)
  target_compile_features(embr_reference_bootloader PRIVATE c_std_11)
  embr_enable_strict_c_warnings_on_sources(main_espidf.c)

  # The info block, flashed to the bl_info partition (board.h).
  set(_embr_bl_info "${CMAKE_CURRENT_BINARY_DIR}/embr_reference_bl_info.bin")
  idf_build_get_property(_embr_python PYTHON)
  add_custom_command(
    OUTPUT "${_embr_bl_info}"
    COMMAND ${_embr_python} -c
            "import struct,sys; open(sys.argv[1],'wb').write(struct.pack('<8I',0x4C424D45,${_embr_ref_bl_version},0x00010000,0x2B,${_embr_ref_board_id_hex},0,0,${_embr_ref_bl_info_crc}))"
            "${_embr_bl_info}"
    COMMENT "Generating embr_reference_bl_info.bin"
    VERBATIM
  )
  add_custom_target(embr_reference_bl_info ALL DEPENDS "${_embr_bl_info}")

  # The whole flash of a fresh board: ESP-IDF's bootloader (where the chip's
  # ROM looks for it), the
  # partition table, the info block and update mode (no app).
  set(_embr_full "${CMAKE_CURRENT_BINARY_DIR}/embr_reference_bootloader-full.bin")
  add_custom_command(
    OUTPUT "${_embr_full}"
    COMMAND ${_embr_python} "${IDF_PATH}/components/esptool_py/esptool/esptool.py"
            --chip ${IDF_TARGET} merge_bin --fill-flash-size ${_embr_ref_esp_flash_size} -o "${_embr_full}"
            ${_embr_ref_esp_bootloader_offset} "${CMAKE_BINARY_DIR}/bootloader/bootloader.bin"
            0x10000 "${CMAKE_BINARY_DIR}/partition_table/partition-table.bin"
            0x17000 "${_embr_bl_info}"
            0x20000 "$<TARGET_FILE_DIR:embr_reference_bootloader>/embr_reference_bootloader.bin"
    # bootloader and partition_table_bin are custom targets, which order the
    # build but add no file dependency: name their outputs too, so a rebuilt
    # bootloader regenerates the merged image.
    DEPENDS embr_reference_bootloader embr_reference_bl_info "${_embr_bl_info}"
            bootloader "${CMAKE_BINARY_DIR}/bootloader/bootloader.bin"
            partition_table_bin "${CMAKE_BINARY_DIR}/partition_table/partition-table.bin"
    COMMENT "Generating embr_reference_bootloader-full.bin"
    VERBATIM
  )
  add_custom_target(embr_reference_bootloader_full ALL DEPENDS "${_embr_full}")
  return()
endif()

add_executable(embr_reference_bootloader main.c)

if(EMBR_HAL_BACKEND STREQUAL "rp2350")
  target_link_libraries(embr_reference_bootloader
    PRIVATE
      ${_embr_ref_bsp_target}
  )
  pico_set_linker_script(embr_reference_bootloader
    ${CMAKE_CURRENT_SOURCE_DIR}/bootloader_rp2350.ld)
  set(_embr_ref_bl_bin "${CMAKE_CURRENT_BINARY_DIR}/embr_reference_bootloader.bin")
  add_custom_command(
    OUTPUT "${_embr_ref_bl_bin}"
    COMMAND "${CMAKE_OBJCOPY}" -O binary
            "$<TARGET_FILE:embr_reference_bootloader>" "${_embr_ref_bl_bin}"
    DEPENDS embr_reference_bootloader
    COMMENT "Generating embr_reference_bootloader.bin"
    VERBATIM
  )
  add_custom_target(embr_reference_bootloader_bin ALL DEPENDS "${_embr_ref_bl_bin}")
  pico_enable_stdio_uart(embr_reference_bootloader 0)
  pico_enable_stdio_usb(embr_reference_bootloader 0)
  pico_set_printf_implementation(embr_reference_bootloader none)
  pico_add_extra_outputs(embr_reference_bootloader)
else()
  target_link_libraries(embr_reference_bootloader
    PRIVATE
      ${_embr_ref_bsp_target}
      CMSIS::STM32::${EMBR_STM32_DEVICE}
      STM32::NoSys
  )
  stm32_add_linker_script(embr_reference_bootloader PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/bootloader.ld)
  # The image runs from RAM (bootloader.ld), so its load segment is RWX.
  target_link_options(embr_reference_bootloader PRIVATE -Wl,--no-warn-rwx-segments)
  stm32_print_size_of_target(embr_reference_bootloader)
  stm32_generate_binary_file(embr_reference_bootloader)
  stm32_generate_hex_file(embr_reference_bootloader)
endif()

target_compile_definitions(embr_reference_bootloader
  PRIVATE
    ${_embr_ref_board_def}
    EMBR_REF_BL_VERSION=${_embr_ref_bl_version}U
    EMBR_REF_BL_INFO_CRC=${_embr_ref_bl_info_crc}U
    EMBR_REF_BL_REQUIRE_BOR=$<BOOL:${EMBR_REF_BL_REQUIRE_BOR}>
)

# ==== Compile Features & Options ==============================================

target_compile_options(embr_reference_bootloader PRIVATE -Os)
target_compile_features(embr_reference_bootloader PRIVATE c_std_11)
embr_enable_strict_c_warnings_on_sources(main.c)
