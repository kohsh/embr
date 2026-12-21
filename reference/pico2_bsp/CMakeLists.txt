# The Raspberry Pi Pico 2, both RP2350 ISAs (1024 x 4 KB QSPI sectors, 256-byte
# page program, dedicated state sector at 0x10010000, app slot at 0x10011000):
# its flash map and its embrBootBsp_t (150 MHz clock, GP22 button, USB; no
# panel). See ../common/EmbrReferenceBoard.cmake for the targets.
embr_reference_board(pico2
  NAMESPACE pico2
  BACKEND rp2350
  PORT embr::boot_port_rp2350
  BSP_LINKS embr::board_rp2350_pico2
)
