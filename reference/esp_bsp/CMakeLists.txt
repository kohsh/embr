# The ESP reference boards, from one set of sources the way pico2_bsp serves
# both RP2350 ISAs: the ESP32-P4 board (esp32p4_pico) and the ESP32-S3 board
# (esp32s3_feather). Each board's directory holds its own data
# (include/embr/reference/esp/board_data.h) and sdkconfig defaults; the
# partition table (partitions.csv) is the same on both.
#
# Targets, for each <chip> (esp32p4, esp32s3):
# - embr_reference_<chip>_board (`embr::reference_<chip>_board`): the board's
#   Embr Boot layout (host and firmware), pure data.
# - embr_reference_<chip>_bsp (`embr::reference_<chip>_bsp`, ESP-IDF only):
#   the board's BSP and boot configuration, also compiled into the 2nd-stage
#   bootloader (EMBR_ESPIDF_BOOTLOADER_SOURCES and
#   EMBR_ESPIDF_BOOTLOADER_INCLUDE_DIRS in the board's presets).

function(_embr_reference_esp_board chip board)
  set(board_target embr_reference_${chip}_board)
  add_library(${board_target} STATIC
    board.c
    include/embr/reference/esp/board.h
    include/embr/reference/esp/usb_identity.h
    ${board}/include/embr/reference/esp/board_data.h
  )
  add_library(embr::reference_${chip}_board ALIAS ${board_target})
  target_include_directories(${board_target}
    PUBLIC
      ${CMAKE_CURRENT_SOURCE_DIR}/include
      ${CMAKE_CURRENT_SOURCE_DIR}/${board}/include
  )
  target_link_libraries(${board_target}
    PUBLIC
      embr::boot_core
      embr::reference_common
  )
  target_compile_features(${board_target} PUBLIC c_std_11)
  embr_enable_strict_c_warnings(${board_target})

  if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "espidf")
    set(bsp_target embr_reference_${chip}_bsp)
    add_library(${bsp_target} STATIC
      bsp.c
      include/embr/reference/esp/bsp.h
    )
    add_library(embr::reference_${chip}_bsp ALIAS ${bsp_target})
    target_link_libraries(${bsp_target}
      PUBLIC
        ${board_target}
        embr::boot_port_espidf
    )
    target_compile_options(${bsp_target} PRIVATE -Os)
  endif()
endfunction()

_embr_reference_esp_board(esp32p4 esp32p4_pico)
_embr_reference_esp_board(esp32s3 esp32s3_feather)
if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "espidf")
  embr_enable_strict_c_warnings_on_sources(bsp.c)
endif()
