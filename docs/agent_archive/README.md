# Agent Plan Archive

Plans that have been **carried out**. They're kept for their history and design
rationale only, and aren't kept up to date: file names, APIs and paths in them may be
stale. For how things work now, see the [documentation](../index.md) and the source.

| Plan | Scope |
| :-- | :-- |
| [`2026-12-24_fuzzing_plan.md`](2026-12-24_fuzzing_plan.md) | Fuzzers for the bootloader, the host's side of an update, the secure link, files and drivers (F-01 to F-24), with corpus replay in CTest and weekly runs in CI |
| [`2026-12-24_licensing_compliance_plan.md`](2026-12-24_licensing_compliance_plan.md) | Vendor-derived files written afresh, and the licence notices checked by the gate (Embr 2.6.3) |
| [`2026-12-26_hal_and_modules_plan.md`](2026-12-26_hal_and_modules_plan.md) | HAL 3.0 on five chips, builds that take only the modules they name, an example for each peripheral that also runs in Renode (Embr 3.0.0) |

When a plan in [`../future_work/`](../future_work/) is finished, move it here and add a row.
