# Fuzzing Plan: Embr

**Status:** phases 1–6 implemented (2026-12-25).

Embr reads bytes it can't trust in four places: the bootloader's USB port,
the host's side of an update, the encrypted network link, and files on disk.
This plan covers those, the drivers underneath them, and the simulator tools.

It takes in F-01 to F-05 of the
[boot design](../design/embr_boot_design.md) (§7.5) under the same IDs and adds
F-06 to F-24. VMX Deck and VMX have plans of their own; VMX Deck's reuses the
build support from phase 1 here and doesn't repeat these targets.

## What fuzzing has to prove

Every target checks for crashes, over-reads, undefined behaviour, leaks and
hangs. That alone finds little in code this small, so each target also has an
**oracle**: a property that must hold for every input. A target without one
isn't finished.

## Targets

Priority: **P1** can brick a device or is reachable before authentication,
**P2** handles outside data, **P3** is local input or developer tools.

### Embr Boot, on the device

| ID | Pri | Interface | Input | Must always hold |
| :-- | :-- | :-- | :-- | :-- |
| F-01 | P1 | `embrBootDecoderFeed()` | Raw bytes, and valid frames with mutations, cut into random chunks | Same frames and counters however the bytes are chunked; a delivered frame encodes back to the same bytes; a valid frame after a delimiter is always delivered |
| F-02 | P1 | `embrBootSessionFeed()`, `embrBootSessionPoll()` on `SimDevice` | A list of operations: commands with chosen fields, raw bytes, time passing, the button, resets | Nothing outside the slot changes; `FakeFlash::violations()` stays 0; a reset and `GET_INFO` always gets an answer; an unverified image is never marked bootable |
| F-03 | P2 | `embrBootImageHeaderCheck()`, `Decode`, `Encode` | 256 bytes plus fuzzed `embrBootImageLimits_t`, half of them re-sealed with `embrBootImageHeaderSeal()` | Same verdict as a separate Python parser; decode then encode gives the same bytes when the reserved fields are zero |
| F-05 | P1 | `embrBootMailboxOnReset()`, then `embrBootBoot()` | A slot, state words, mailbox and reset cause, each valid, damaged or random | `EMBR_BOOT_BOOT_JUMP` only for an image an independent check accepts; the stack pointer and entry lie in range; no write outside the slot |
| F-22 | P1 | F-02's operations with `FakeFlash::armCut()` at fuzzed points, including double cuts | Operations and cut points | The design's I-1 to I-6 after every power-on. This adds coverage guidance to X-05 to X-07; it doesn't replace them |
| F-23 | P2 | `embrBootAppInit()`, `CheckIn`, `Service`, `Confirm`, `IsConfirmed` on a fake `embrBootAppPort_t` | Info block, mailbox, slot, state words, call order | Never reads or programs outside the slot and state words; the watchdog is fed only after every task checked in; `Confirm` returns true only if the slot reads back confirmed |
| F-24 | P3 | `embrBootInfoBlockIsValid()`, `embrBootMailboxIsValid()`, `Seal`, `Reset` | Structures with random and sealed CRCs | Sealed is always valid; any single changed bit makes it invalid |

### Embr Boot, on the host

| ID | Pri | Interface | Input | Must always hold |
| :-- | :-- | :-- | :-- | :-- |
| F-04 | P2 | `BootloaderClient::getInfo()`, `status()`; `embrBootInfoDecode()`, `embrBootInfoForEachTlv()` | Replies from a hostile device: valid frames around fuzzed payloads | Only the documented exceptions; unknown TLVs change nothing; TLV data stays inside the payload |
| F-06 | P2 | `Package::parse()` | A whole file, half with a valid header CRC | `PackageError` or a package whose `bytes()` equals the input; never signed by a key that didn't sign it |
| F-07 | P2 | `ReleaseCatalog::parseReleaseListJson()`, `parseGitHubReleasesJson()`, `select()` | JSON from a dictionary and mutations, with deep nesting | `ReleaseCatalogError` or a result; no deep recursion; drafts are never offered |
| F-08 | P2 | `checksumFor()`, `verifyDownload()`, `parseVersionCode()`, `PackageBuilder::parseVersion()` | Checksum text, asset names, payloads, versions | `Valid` only if the listed SHA-256 matches; a version formats and parses back to the same value |
| F-19 | P1 | `Updater::run()` against `SimDevice`, through `FaultyTransport` | Drops, corruption and delays at fuzzed points, then a clean retry | Always ends; success only if the device holds that exact image; a clean retry always succeeds |

### Embr Link

| ID | Pri | Interface | Input | Must always hold |
| :-- | :-- | :-- | :-- | :-- |
| F-09 | P1 | `embrCobsDecode()`, `embrCobsEncode()`, `embrFrameDecoderFeed()` | Raw bytes; packets with chunk sizes and buffer capacities | Encode then decode is the identity; output never passes its capacity; same result for any chunking |
| F-10 | P1 | `embrLinkChannelFeed()`, `embrLinkChannelSeal()`, both roles | Raw bytes before the handshake; then real records with a bit changed, replayed, reordered, cut short | Plain bytes out are always a prefix of the bytes sealed; any tampering ends in `FAILED` for good; nothing is delivered before `ESTABLISHED` |
| F-11 | P2 | `SecureHostTransport`, `SecureClientTransport` over `InMemoryTransport` | Bytes, chunk sizes, `start`, `stop`, `send` and disconnects in any order | No deadlock; no callback after `stop()` returns; no plain bytes on the wire once encrypted |
| F-12 | P2 | `PairingStore::setFile()`, `HostKey::loadOrCreate()`, `Hex::decode()` | File contents: raw, and valid with changed fields | A damaged line pairs nobody; saving and loading keeps the devices; a bad key file never yields a key |
| F-13 | P1 | `PairingStore`: `beginPairing`, `pair`, `approve`, `authenticate`, `revoke`, with a fake clock | A list of operations | Agrees with a simple model: only issued, unrevoked tokens authenticate; a code works once, before it expires, within the attempt limit; at most `kMaxDevices` after adding to a store that was within it |
| F-21 | P3 | `scoreSerialPort()`, `findBestSerialPort()`, `formatSerialPortInfo()` | Port lists with odd strings, VIDs and PIDs | The result is in the list and doesn't depend on its order, apart from ties |

### Drivers

These run on the fake HAL and OS objects in `src/drv/tests/DriverFakes.h`,
shared with `src/drv/tests/DriversTest.cpp`.

| ID | Pri | Interface | Input | Must always hold |
| :-- | :-- | :-- | :-- | :-- |
| F-14 | P1 | `embrDrvSerialUsbOnSetupIsr()`, the data, reset, suspend and disconnect callbacks, `Read`, `Write` | 8-byte setup packets, OUT data and bus events in any order | Never sends more than `wLength`; ring indices stay in range; bytes come out in order; a reset always leads back to a working enumeration |
| F-15 | P1 | `embrLiteDwc2PcdIrqHandler()`, `embrLiteDwc2CdcIrqHandler()` through `embrLiteDwc2Platform_t`'s register functions | Register read values | Always returns (every wait has a bound); FIFO reads never pass the buffer. This is the bootloader's USB on some boards |
| F-16 | P2 | `embrDrvSerialUartOnRxByteIsr()`, `OnTxEmptyIsr`, `Read`, `Write` | Bytes and calls interleaved | Order kept; overflow drops bytes without corrupting the ring |
| F-17 | P3 | `embrDrvEncoderPoll()` | Counter values, button levels, time steps, configurations | Detents add up to the counter's movement across wrap-around; one press gives one event; `maxEvents` is respected |
| F-18 | P3 | `embrDrvSt7789FlushRect()` on a fake SPI | Rectangles and panel configurations | Nothing sent outside the panel; the byte count matches the clipped rectangle |

### Simulator and developer tools

| ID | Pri | Interface | Input | Must always hold |
| :-- | :-- | :-- | :-- | :-- |
| F-20 | P3 | `FrameStreamParser`, `parseFrameHeader()`, `parseUsbHostState()`, `parsePanelSimOptions()`, `parseTimedArg()`, `wrapPanelText()`, `KnobController` | Bytes, command lines, mouse events | Resynchronizes after garbage; any chunking gives the same frames; every button press gets its release |

The Python image tools (`python/embr/boot/full_image.py`,
`validate_images.py`) get property tests in `test_boot_tools.py` instead: the
Intel HEX and UF2 output, read back, must equal the input runs.

## Getting past the checks

Random bytes almost never carry a valid CRC, hash, signature or MAC, so a
plain harness would only exercise the rejection path.

- **Build the input, don't guess it.** F-02 to F-06, F-10 and F-22 read the
  fuzzer's bytes as a list of operations and fields (`FuzzedDataProvider`),
  then add the framing and CRCs. About one input in eight stays damaged.
- **Don't switch checks off.** No `#ifdef FUZZING` in product code. Signed
  images use the test key from `src/boot/tests/TestKeys.h`, prepared once at
  start-up, since signing is slow.
- **Fixed randomness.** Channel keys, `FakeFlash`'s seed and every clock come
  from the input. Code that reads the real clock or `SecureRandom` is fed
  through the hooks it already has (`PairingStore::Clock`,
  `HostKey::fromSecret()`).
- **The simulator must not be the finding.** `FakeFlash` throws
  `std::out_of_range` for an address outside its flash. F-02, F-05 and F-22
  report that as a core bug with the operation list, not as an exception.
- **Both flash rules.** F-02, F-05 and F-22 run on the Black Pill layout and
  on a strict-ECC one like the G474's; the input picks.

## Found while planning

`PairingStore` accepted any 64-bit timestamp from its file and converted it to
clock ticks, which overflowed (confirmed under UBSan). Fixed in `link_pairing`
1.0.1: a line with a time the clock can't hold is skipped like any other
damaged line. Its test file is a good first F-12 corpus entry.

## Build

- `cmake/EmbrFuzz.cmake` with
  `embr_add_fuzzer(<name> SOURCES ... LIBS ... CORPUS ... [DICT ...])`. VMX
  Deck gets it with the rest of Embr's CMake modules.
- Harnesses in `src/<part>/fuzz/`, beside `tests/`; seeds in
  `src/<part>/fuzz/corpus/<name>/`, small and reviewed like code.
- Each harness is one `LLVMFuzzerTestOneInput()` built two ways:
  1. **`host-fuzz` preset** (option `EMBR_BUILD_FUZZERS`, off by default):
     Clang with `-fsanitize=fuzzer,address,undefined`, and
     `-fno-sanitize-recover=undefined` so that a finding stops the run. The
     libraries under test need `fuzzer-no-link`, or there is no coverage.
  2. **Corpus replay** in every normal host preset: a small `main()` runs each
     seed through the harness as a ctest test (label `fuzz-corpus`). This needs
     no libFuzzer, so it covers MSVC, GCC, ASan and TSan too.
- On macOS, Apple's Clang has no libFuzzer. The preset takes Homebrew's LLVM;
  LLVM 23.1.7 was checked and works.
- `python3 embr.py --run fuzz [--target NAME] [--seconds N]` builds and runs
  locally; `--run fuzz-min` minimizes a crash or merges a corpus.
- Fuzz targets are not modules: no `module.cmake`, no `@since`, nothing
  installed, and nothing product-specific.

## CI

All of it on Ubuntu. macOS runners are scarce and add nothing here.

| When | What | Budget |
| :-- | :-- | :-- |
| Every pull request, all systems | Corpus replay, in the host test jobs | Seconds |
| Pull requests touching `src/` | Every target, sharded over two jobs | 30 s a target |
| Weekly and by hand | Every target, sharded, with the corpus kept in the Actions cache | 1 h a target (the design's S-03) |

The boot design asks for 60 s a target on pull requests, written for five
targets. With 24, 30 s keeps each shard to about 6 minutes of fuzzing. Record
the change in the design when phase 1 lands.

A weekly run merges what it learned back into the cache (`-merge=1`). Only
minimized, meaningful inputs are committed.

## When a target finds something

1. Minimize it and reproduce it locally. A finding is never called flaky: if it
   doesn't reproduce, the harness has hidden state, and that is the bug.
2. Fix the cause, not the symptom, in its own commit (`fix(<part>): ...`).
3. Commit the input to the corpus and, where it reads better, a unit test.
4. For the bootloader, check whether released versions are affected. Installed
   bootloaders can't be updated over USB, so the host may need a workaround
   keyed on capabilities.

**Decided (2026-12-25):** findings may appear in the public CI logs and
artifacts, network-facing targets included. A failing job uploads its
minimized input.

## Order

| Phase | Work | Done when |
| :-- | :-- | :-- |
| 1 | `EmbrFuzz.cmake`, the preset, the recipe, corpus replay, F-09 | **Done.** F-09 runs locally and in CI, and a bug planted in COBS is found |
| 2 | F-01, F-02, F-05, F-22 | **Done.** Oracles and corpora built on both flash layouts; CI soak runs 1 h each |
| 3 | F-10, F-13, F-12, F-11 | **Done.** Oracles and corpora built; CI soak runs 1 h each |
| 4 | Shared driver fakes, F-14, F-15 | **Done.** `DriverFakes.h` extracted; F-14 and F-15 oracles and corpora built |
| 5 | F-04, F-06, F-07, F-08, F-19, F-03 | **Done.** Oracles, corpora, and Python image tool / header property tests built |
| 6 | F-16, F-17, F-18, F-20, F-21, F-23, F-24 | **Done.** All 24 targets built, replayed, and wired into CI |

For every target, check line coverage of the code it aims at
(`-fprofile-instr-generate -fcoverage-mapping`) and explain what it can't
reach. Also **plant a bug** the oracle should catch, and confirm that it does,
before trusting a quiet run.

## Not covered

- **Monocypher, Asio, FreeRTOS and vendor SDKs.** Their maintainers test them;
  F-10 covers how Embr uses the cryptography.
- **Register-level port code** (`src/boot/port/*`, `src/hal/*` for real chips).
  Renode covers it; its behaviour is mostly the hardware's.
- **Operating system serial and socket code** (`SerialTransport`, `Tcp*`,
  the port enumerators). Too slow and unrepeatable to fuzz well; the
  integration tests cover it.
- **Timing and signal-level faults.** Those need the bench.
