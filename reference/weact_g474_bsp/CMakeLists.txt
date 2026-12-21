# The WeAct STM32G474CE (256 x 2 KB dual-bank pages, 8-byte double-word strict
# ECC): its flash map and its embrBootBsp_t (8 MHz crystal, KEY button on PC13,
# USB; no panel). See ../common/EmbrReferenceBoard.cmake for the targets.
embr_reference_board(weact_g474
  NAMESPACE weact_g474
  BACKEND stm32g4
  PORT embr::boot_port_stm32g4
)
