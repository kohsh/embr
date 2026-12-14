# Embr Panel Simulator Engine

**Component** (C++20, host). The host side of a board's front panel in
Renode, with no window: a product draws its own panel (SDL2 or anything
else) on it, and its unit tests drive it headless.

- `RenodeBridgeClient`: a reconnecting client of
  [`EmbrPanelBridge`](../../../renode/README.md). It takes the panel's
  frames, LED and backlight, and sends knob turns and presses.
- `FrameStreamParser`, `parseFrameHeader`, `encodeEncoderCmd` and
  `encodeButtonCmd`: the bridge's wire format, parsed from chunks of any
  size.
- `UsbHostLink`: the emulated computer's command port (`EmbrUsbOtgFs`):
  sleep and wake, opening the serial port, the 1200-baud touch, resets
  and power cuts.

[Embr Boot's firmware bench](../../boot/bench/README.md) updates the board
from the same simulator.

API: [`embr_sim_panel`](https://kohsh.github.io/embr/group__embr__sim__panel.html).
