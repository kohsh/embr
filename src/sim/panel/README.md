# Embr Panel Simulator Engine

**Component** (C++20, host). Toolkit-free host digital twins for boards using
Embr's [drivers](../../drv/README.md) in [Renode](../../../renode/README.md): a
product drops these into its SDL2 (or other GUI / headless) simulator and keeps
only its board configuration and window drawing. See
[Digital Twins](../../../docs/topics/digital_twins.md) for the full 1:1 mapping.

- `RenodeBridgeClient`: a reconnecting client of
  [`EmbrPanelBridge`](../../../renode/README.md) (`embr::drv_st7789`
  framebuffer, `embr::drv_led`, `embr::drv_backlight`, and `embr::drv_encoder`
  commands via `sendCommand()` / `sendCommands()`).
- `FrameStreamParser`, `parseFrameHeader`, `encodeEncoderCmd` and
  `encodeButtonCmd`: the bridge's wire format, parsed from chunks of any
  size.
- `KnobController` and `KnobWidget`: host-side twin of `embr::drv_encoder`
  (`EmbrQuadEncoder.cs`, `EmbrRp2350PioEncoder.cs`, `EmbrEspPcnt.cs`) — any
  number of rotary knobs with wheel, click-or-drag detents and timed
  long-presses.
- `computePanelLayout`, `PanelRect` and `PanelLayout`: LCD upscaling, knob row
  placement and optional sidebar strip.
- `parsePanelSimOptions`, `takeDueSteps` and `wrapPanelText`: CLI options,
  scripted timed steps (`--press`, `--snapshot`, `--caption`, `--quit-after`)
  and text wrapping.
- `UsbHostLink`: host-side twin of `embr::drv_serial_usb`
  (`EmbrUsbHostServer.cs` with `EmbrUsbOtgFs.cs`, `EmbrStm32UsbFs.cs`, or
  `EmbrRp2350Usb.cs`: sleep and wake, opening the serial port, the 1200-baud
  touch, resets and power cuts).

[Embr Boot's firmware bench](../../boot/bench/README.md) adds `BenchHost` and
`BenchSidebar` on top of `UsbHostLink` for fault-injected updates.

Unit tests live in `tests/` (`PanelSimTest.cpp`, `PanelControlsTest.cpp`).

API: [`embr_sim_panel`](https://kohsh.github.io/embr/group__embr__sim__panel.html).
