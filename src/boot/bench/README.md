# Embr Boot Firmware Bench

**Component** (C++20, host). Updates an emulated board through Embr Boot
from a desktop simulator, on the emulated computer's port:

- `FirmwareBench`: lists a folder's packages and runs one update at a
  time on a worker thread, reporting its stage and progress. It can
  reset the board, cut its power or put the computer to sleep
  mid-update, through [the panel engine's](../../sim/panel/README.md)
  `UsbHostLink`.
- `FaultyTransport`: a `ByteTransport` that corrupts one write's data
  byte, or drops the link, at a chosen point.
- `BenchSidebar`: toolkit-free layout and selection state for a host USB,
  board reset/power and fault-injected firmware update sidebar, with
  customizable labels (`BenchSidebarLabels`).
- `BenchHost`: drop-in controller wiring `UsbHostLink`, `FirmwareBench`,
  `BenchSidebar` and reset-while-holding-button timers together for any
  front-panel simulator (host counterpart to `embr::drv_serial_usb` + the
  board's USB twin — `EmbrUsbOtgFs.cs`, `EmbrStm32UsbFs.cs`, or
  `EmbrRp2350Usb.cs` on `EmbrUsbHostServer.cs` — + Embr Boot; see
  [Digital Twins](../../../docs/topics/digital_twins.md)).

The consent prompt is the product's to name (`consentPrompt`).

Unit tests live in `tests/` (`BenchTest.cpp`, `BenchSidebarTest.cpp`).

API: [`embr_boot_bench`](https://kohsh.github.io/embr/group__embr__boot__bench.html).
