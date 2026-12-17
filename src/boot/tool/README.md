# Embr Boot Tool

**Container** (C++20, host executable `embr_boot_tool`). The test host
over [Embr Boot Update](../update/README.md), printing `key=value`
lines for scripts:

- `keygen`, `pubkey`: Ed25519 signing keys (32-byte seed, hex)
- `pack`, `inspect`: build and check `.embr` packages
- `info`, `update`, `reboot`: talk to a bootloader on `--port` (a serial
  device or `tcp:HOST:PORT`), or on the serial port that matches the
  bootloader's USB identity (`--usb-manufacturer`, `--usb-product`,
  `--usb-serial-prefix`; it prints `port=`). `update --no-host-checks` sends
  what this computer would refuse, to test the device's own checks.
- `enter`: the 1200-baud touch, on `--port` or the port that matches the
  app's USB identity
