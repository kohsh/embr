# The ESP reference boards, from one set of sources the way pico2_bsp serves
# both RP2350 ISAs: the ESP32-P4 board (esp32p4_pico) and the ESP32-S3 board
# (esp32s3_feather). Each board's directory holds its own data
# (include/embr/reference/esp/board_data.h) and sdkconfig defaults.
#
# Targets, for each <chip> (esp32p4, esp32s3):
# - embr_reference_<chip>_board (`embr::reference_<chip>_board`): the board's
#   Embr Boot layout (host and firmware), pure data.
# - embr_reference_<chip>_bsp (`embr::reference_<chip>_bsp`, ESP-IDF only):
#   the board's BSP and boot configuration, also compiled into the 2nd-stage
#   bootloader (EMBR_ESPIDF_BOOTLOADER_SOURCES and
#   EMBR_ESPIDF_BOOTLOADER_INCLUDE_DIRS in the board's presets).

# The partition table is the same on both. See
# ../common/EmbrReferenceBoard.cmake for the targets.
embr_reference_board(esp32p4
  NAMESPACE esp
  BACKEND espidf
  PORT embr::boot_port_espidf
  DATA_DIR esp32p4_pico
)
embr_reference_board(esp32s3
  NAMESPACE esp
  BACKEND espidf
  PORT embr::boot_port_espidf
  DATA_DIR esp32s3_feather
)
