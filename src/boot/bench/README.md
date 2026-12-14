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

The consent prompt is the product's to name (`consentPrompt`).

API: [`embr_boot_bench`](https://kohsh.github.io/embr/group__embr__boot__bench.html).
