# HAL Backend: Host

**Backend** (C11, host; `embr::hal_host`). The [HAL](../README.md)'s
factories on the host, all failing: drivers link everywhere, and host tests
give them fake HAL objects instead.

Unit tests in `tests/` (`embr_hal_host_tests`, CTest label `hal_host`) exercise
every stub factory, IRQ handler, clock/timer, sleep, and system tick entry
point on the host.
