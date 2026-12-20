# The ESP32-S3 reference board: its Embr Boot layout (host and firmware) and,
# on ESP-IDF, its BSP and boot configuration (also compiled into the 2nd-stage
# bootloader: EMBR_ESPIDF_BOOTLOADER_SOURCES in the firmware-esp32s3 presets).

set(embr_reference_esp32s3_board_sources
  board.c
  include/embr/reference/esp32s3/board.h
  include/embr/reference/esp32s3/usb_identity.h
)
add_library(embr_reference_esp32s3_board STATIC ${embr_reference_esp32s3_board_sources})
add_library(embr::reference_esp32s3_board ALIAS embr_reference_esp32s3_board)
target_include_directories(embr_reference_esp32s3_board
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(embr_reference_esp32s3_board
  PUBLIC embr::boot_core
)
target_compile_features(embr_reference_esp32s3_board PUBLIC c_std_11)
embr_enable_strict_c_warnings(embr_reference_esp32s3_board)

if(EMBR_TARGET STREQUAL "firmware" AND EMBR_HAL_BACKEND STREQUAL "espidf")
  add_library(embr_reference_esp32s3_bsp STATIC
    bsp.c
    include/embr/reference/esp32s3/bsp.h
  )
  add_library(embr::reference_esp32s3_bsp ALIAS embr_reference_esp32s3_bsp)
  target_link_libraries(embr_reference_esp32s3_bsp
    PUBLIC
      embr::reference_esp32s3_board
      embr::boot_port_espidf
  )
  target_compile_options(embr_reference_esp32s3_bsp PRIVATE -Os)
  embr_enable_strict_c_warnings_on_sources(bsp.c)
endif()
