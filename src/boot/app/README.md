# Embr Boot App

**Component** (C11, host and firmware; `embr::boot_app`). The app's side of
the boot contract: what an app the Embr Boot bootloader starts does to stay
installed. It provides the mechanisms; the app makes the choices.

| Call | What it does |
| :-- | :-- |
| `embrBootAppInit` | Reads what the bootloader left: is the app running from the slot under a valid bootloader (managed), and why it last reset |
| `embrBootAppCheckIn`, `embrBootAppService` | Feed the watchdog the bootloader started (about 8 s), only once every task has checked in since the last feed |
| `embrBootAppConfirm` | Programs the slot's `CONFIRMED` word: the image stops being on trial |
| `embrBootAppClearCrashes` | Zeroes the mailbox's crash count, after the app has run long enough |
| `embrBootAppFaultReset` | Records a fault in the mailbox for the bootloader's crash count, then resets |
| `embrBootAppEnterBootloader` | Asks for update mode (the 1200-baud touch), then resets |
| `embrBootAppInfo`, `embrBootAppResetCause` | The bootloader's version and capabilities, and the reset cause it saw |

An app that isn't managed (linked from the start of flash, say) can make the
same calls: they don't touch the slot or the mailbox, and the watchdog isn't
fed (nothing started it). So one app's sources build both ways.

The platform comes as an `embrBootAppPort_t`: granule-sized flash
programming (`pfnProgram`), optional flash read (`pfnRead`), the watchdog,
reset, the vector table's address, and an optional confirm hook (`pfnOnConfirm`).
Built-in ports cover [STM32F4](stm32f4/README.md),
[STM32G4](stm32g4/README.md), [RP2350](rp2350/README.md), and
[ESP-IDF](espidf/README.md); the host tests (A-* in
[Embr Boot Tests](../tests/README.md)) use a fake.

API: [`embr_boot_app`](https://kohsh.github.io/embr/group__embr__boot__app.html).
