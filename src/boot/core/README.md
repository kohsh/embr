# Embr Boot Core

**Component** (C11, host and firmware). The bootloader without a platform:
the boot decision (`embrBootBoot()`: requested, button, no app,
unfinished, corrupt, failed trials, crash loop) and the update-mode session
(`embrBootSessionFeed()`, `embrBootSessionPoll()`) with its
asynchronous erase, resumable uploads, consent and idle timeout. All flash,
time and transport access goes through `embrBootHal_t`, which a board's
firmware (through the [STM32F4 port](../port/stm32f4/README.md)) and the
host simulator in [Embr Boot's tests](../tests/README.md) each supply.

API: [`embr_boot_core`](https://kohsh.github.io/embr/group__embr__boot__core.html).
