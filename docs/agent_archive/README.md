# Agent Plan Archive

Plans that have been **carried out**. They're kept for their history and design
rationale only, and aren't kept up to date: file names, APIs and paths in them may be
stale. For how things work now, see the [documentation](../index.md) and the source.

| Plan | Scope |
| :-- | :-- |
| [`2026-12-24_fuzzing_plan.md`](2026-12-24_fuzzing_plan.md) | Fuzzers for the bootloader, the host's side of an update, the secure link, files and drivers (F-01 to F-24), with corpus replay in CTest and weekly runs in CI |
| [`2026-12-24_licensing_compliance_plan.md`](2026-12-24_licensing_compliance_plan.md) | Vendor-derived files written afresh, and the licence notices checked by the gate (Embr 2.6.3) |
| [`2026-12-26_hal_and_modules_plan.md`](2026-12-26_hal_and_modules_plan.md) | HAL 3.0 on five chips, builds that take only the modules they name, an example for each peripheral that also runs in Renode (Embr 3.0.0) |
| [`2026-12-26_low_power_plan.md`](2026-12-26_low_power_plan.md) | One interface for sleeping, on six boards: the core, the clocks, or everything but the chip's always-on part; also under FreeRTOS and behind Embr Boot (Embr 3.1.0 to 4.0.1) |
| [`2026-12-28_reproducible_firmware_plan.md`](2026-12-28_reproducible_firmware_plan.md) | The same layout from any build tool on any host: pinned and checked toolchains, no build dates, linker scripts that sort what the link line or an archive would order, and the Layout workflow that compares hosts and build tools on all six boards (Embr 4.3.0 to 5.3.0, VMX Deck 0.8.3 on) |
| [`2027-01-01_coverage_plan.md`](2027-01-01_coverage_plan.md) | Host-test coverage from 84.2 % to 94.6 % of lines, and branches from 66.1 % to 80.4 %: embr::boot_sim, the boot tool and FirmwareBench under test, serial enumerators and HAL stubs against fakes, faults on demand, the Renode boot suites' host lines, and a weekly trend (Embr 5.4.0) |

When a plan in [`../future_work/`](../future_work/) is finished, move it here and add a row.
