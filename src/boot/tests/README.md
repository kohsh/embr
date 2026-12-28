# Embr Boot Tests

**Tests** (C++20, executable `embr_boot_tests`, ctest label `boot`).
Embr Boot's host tests, run against [reference board](../../../reference/README.md)
flash maps and parameterized across flash geometries:

- `FirmwareImageTest`, `BootloaderProtocolTest`: the shared formats
- `BootDecisionTest` (B01-B12), `UpdateFlowTest` (H01-H15): the
  [Embr Boot Core](../core/README.md) and
  [Embr Boot Update](../update/README.md) on a
  simulated device (`sim/SimDevice`) whose flash (`sim/FakeFlash`) only
  clears bits, takes time to erase and can lose power at any operation
- `SessionTest` (M01-M13): the update session, message by message: what no
  well-behaved host sends, and what a flash or a board can do in between.
- `PowerCutTest` (X01-X04): a power cut at every flash operation of an
  update, parameterized across STM32F4 (4 B word), STM32G4 (8 B strict ECC),
  and QSPI (256 B page + dedicated state sector) geometries; the device must
  stay safe and converge
- `StreamTransportTest` (H16-H17): an update over TCP
- `LinkByteTransportTest`: `embr::boot::LinkByteTransport` framing and timeouts
  over Embr Link transports
- `ReleaseCatalogTest`: `embr::boot::ReleaseCatalog` release-list parsing,
  GitHub Releases adaptation, board filtering, and `SHA256SUMS` verification
- `DeviceUpdaterTest`: `embr::boot::DeviceUpdater` end-to-end orchestration
  (1200-baud touch, matching the bootloader by chip ID, running `Updater`,
  and waiting for the app to come back)
- `BootAppTest` (A01-A14): [Embr Boot App](../app/README.md) on a fake
  port: managed or not, watchdog rounds, confirmation, the crash count,
  fault records and the touch
- `test_boot_tools.py` (`BootTools.Python`): `embr.boot.full_image` and
  `embr.boot.install_bootloader`

`keys/test_signing_seed.hex` is the test-only signing key: it signs nothing
that ships.

`python3 embr.py --run boot-coverage` checks that these tests take every branch of the core, the
image format, the protocol and the contract. The few that none can take are listed in
`python/embr/boot/coverage.py`, each with the reason.
