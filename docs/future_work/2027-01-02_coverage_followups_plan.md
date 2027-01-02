# Coverage Follow-ups

**Status:** in progress (written 2027-01-02; F1 and F2 done, F3 left). What the
[coverage plan](../agent_archive/2027-01-01_coverage_plan.md) left open: each item was found
while it ran and is outside what it measured.

| Stage | What | State |
| :-- | :-- | :-- |
| F1 | Why the ESP32-S3 twin runs one image on two timelines | Done (2027-01-02) |
| F2 | E6's reset from inside the twin on the RP2350 and ESP32 boards | Done (2027-01-02) |
| F3 | What the host RNG stub answers for bad arguments | To do |

## F1. The ESP32-S3 twin's two timelines

The `os_sleep --auto-sleep` example on `esp32s3_feather` ran the same image on more than one
emulated timeline (8 runs in 10 one way, locally, or several timelines under load). They agreed
until a light-sleep wake; then one slept again at once and the other ran on. In the rarer
timelines the LED's longest turn could exceed 94 ms (up to 94.4 ms), so
`examples/os_sleep/twin.py` gave that board 5 ms around its 90 ms turn, against 4 ms elsewhere
(PR 116).

**Found (2027-01-02):** a host thread-startup race in Renode 1.17.1 when unhalting a core.
Setting `cpu.IsHalted = false` calls `BaseCPU.StartCPUThread()`, which spawns a new host thread
for the core without waiting for `CpuThreadBody()` to set `cpu.TimeHandle.SinkSideActive = true`.
When `EmbrEspSleep`'s wake callback returns before the new thread sets `SinkSideActive`,
`MasterTimeSource.InnerExecute()` can reach `TimeHandle.WaitUntilDone()` with
`Enabled && !SinkSideActive && !reportPending`: Renode treats that core as blocked
(`isDone = false`), moves its handle from `Ready` to `NotReady`, and on the next turn re-appends
it to the tail of `Ready`, flipping the two cores' serial execution order (`[cpu1, cpu]` to
`[cpu, cpu1]`). In `MasterTimeSource`, `ElapsedVirtualTime` is the minimum `TotalElapsedTime`
across handles, so the core that runs second advances `ElapsedVirtualTime` mid-quantum on
`ReportProgress()`, shifting `RTC_CNTL` timestamps and `CCOUNT` just enough to flip ESP-IDF's
`final_sleep_duration_us <= min_sleep_duration_us` check.

**Fixed:** `EmbrEspSleep.Unhalt()` sets `cpu.IsHalted = false` and spins until
`cpu.TimeHandle.SinkSideActive` becomes `true` (unless paused, halted, or detaching), used by
`EmbrEspSleep` (`Look` and `Release`), `EmbrEspRtcDomain.SetStall()`, `EmbrEspS3System`, and
`EmbrEspP4HpClkrst`. `examples/os_sleep/twin.py` is back to the 4 ms limit for every board.

## F2. A deterministic E6 reset on the RP2350 and ESP32 twins

`python/embr/renode/boot_e2e.py`'s E6 resets the board in the middle of an upload. On the STM32
twins the twin resets itself from a watchpoint on a write 2 KB into the body (PR 120). The
RP2350 and ESP32 bootloaders write the slot through their flash controllers, not with bus
writes, so there E6 previously reset when the script saw the tool's first progress line from
the writing stage. The rest of a 6 KB body can finish first: that is how E6 failed on the STM32
twin in the Coverage job, twice in four runs, before PR 120.

Done (2027-01-02): `EmbrRp2350Flash` (`sysbus.flash_ctl`) and `EmbrEspSpiFlash`
(`sysbus.spiflash`) now expose one-shot `ResetOnProgram(address)` and `ClearResetOnProgram()`
hooks (off unless armed) that call `machine.RequestReset()` when programming the target
address. `python/embr/renode/boot_e2e.py` arms the board's `reset_flash` peripheral at
`load_address + 0x800` (2 KB into the body, matching the STM32 watchpoint), verifies the hook
fired, and disarms it after the upload.

## F3. The host RNG stub's answers

`src/hal/host/rng_stub.c` returns `EMBR_HAL_UNSUPPORTED` for every call. `embr/hal/rng.h`
allows that on chips without a hardware RNG, but also documents `EMBR_HAL_INVALID` for a null
buffer and `EMBR_HAL_OK` for a length of 0.

Done when: the header says which comes first for a chip without an RNG, and the stub and its
test agree with it.
