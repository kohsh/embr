# Embr Boot Update

**Component** (C++20, host). What a host app needs to update a device:
`Package` and `PackageBuilder` (`.embr` files, signing),
`BootloaderClient` (the protocol over any `ByteTransport`, with retries),
`Updater` (the whole flow: compatibility, consent, erase, resumable
upload, verify, reboot), `DeviceUpdater` (end-to-end host update:
1200-baud touch, matching the bootloader port by chip ID, running
`Updater`, and waiting for the app to return), `ReleaseCatalog` (discovering firmware packages in
a release list or GitHub Releases response, filtering by board and checking
downloads against `SHA256SUMS`), `LinkByteTransport` (a `ByteTransport` over
any [Embr Link](../../link/README.md) transport) and `StreamTransport` (a
serial port or `tcp:HOST:PORT` on Embr Link, and the 1200-baud touch).

Used by [Embr Boot Tool](../tool/README.md), [Embr Boot Firmware Bench](../bench/README.md), and product host apps.

API: [`embr_boot_update`](https://kohsh.github.io/embr/group__embr__boot__update.html).
