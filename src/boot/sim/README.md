# Embr Boot Simulated Board

**Test support** (C++20, host; `embr::boot_sim`). A board that runs the real
Embr Boot core (`embr::boot_core`) on a strict flash model, for host tests
and fuzzers that need a bootloader to talk to:

- `FakeFlash`: the flash, with the real part's rules (erase before write,
  word writes, sector sizes), and power cuts at any operation.
- `SimDevice`: the board: the boot decision, the bootloader session, model
  apps chosen by a tag in the image (`GOOD`, `NUSB`, `HANG`, `CRSH`,
  `LATE`; `makeAppBody()`), simulated time, resets, the button, sleep and
  power cuts.
- `SimTransport`: a `ByteTransport` to a `SimDevice`, in the same process.
- `TcpSimServer`: serves a `SimDevice` on 127.0.0.1, one client at a time,
  for the updater's `tcp:` transport.

It is board-neutral: a test passes its board's flash layout and board ID in
`SimDevice::Options`, and its slot's load address and RAM start to
`makeAppBody()`, as a product passes its board's values to Embr Boot.

`embr_boot_sim_server` (built with Embr's tests, in `src/boot/tests/sim/`)
serves one reference Black Pill over TCP, for tests of a host tool such as
`embr_boot_tool`. It prints `port=<n>` and serves until its standard input
closes; `--key <seed file>` puts that seed's public key in key slot 0.

It is test support: built with every host build, documented, versioned like
any module, but not part of an installed package. Embr Boot's own tests
(`src/boot/tests/`) and fuzzers (`src/boot/fuzz/`) use it; their helpers
(keys, packages) stay in `src/boot/tests/sim/`.
