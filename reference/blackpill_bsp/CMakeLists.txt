# The STM32F411CE Black Pill (8 sectors of 16 to 128 KB): its flash map and its
# embrBootBsp_t (25 MHz crystal, KEY button on PA0, USB; no panel). See
# ../common/EmbrReferenceBoard.cmake for the targets.
embr_reference_board(blackpill
  NAMESPACE blackpill
  BACKEND stm32f4
  PORT embr::boot_port_stm32f4
)
