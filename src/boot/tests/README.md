# Embr Boot Tests

**Tests** (C++20, executable `embr_boot_tests`, ctest label `boot`).
Embr Boot's host tests, on the [reference board](../../../reference/README.md)'s
flash map:

- `FirmwareImageTest`, `BootloaderProtocolTest`: the shared formats
- `BootDecisionTest` (B01-B12), `UpdateFlowTest` (H01-H15): the
  [Embr Boot Core](../core/README.md) and
  [Embr Boot Update](../update/README.md) on a
  simulated device (`sim/SimDevice`) whose flash (`sim/FakeFlash`) only
  clears bits, takes time to erase and can lose power at any operation
- `PowerCutTest` (X01-X04): a power cut at every flash operation of an
  update; the device must stay safe and converge
- `StreamTransportTest` (H16-H17): an update over TCP
- `BootAppTest` (A01-A14): [Embr Boot App](../app/README.md) on a fake
  port: managed or not, watchdog rounds, confirmation, the crash count,
  fault records and the touch

`keys/test_signing_seed.hex` is the test-only signing key: it signs nothing
that ships.
