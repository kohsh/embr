# Embr Boot App Port: ESP-IDF

**Component** (C11, firmware). Implements `embrBootAppPort_t` for ESP-IDF
apps that Embr Boot's ESP-IDF 2nd-stage bootloader starts from the slot
(`ota_0`; see [the boot port](../../port/espidf/README.md)).

- Addresses are **flash offsets**: `embrBootAppConfig_t::pSlot` is the slot's
  offset, read and programmed through ESP-IDF's bootloader_support flash API;
  the "vector table" is the running app partition's offset, so the app is
  managed when it runs from the slot body.
- `embrBootAppEspidfMailbox()` is the mailbox in the bootloader's RTC
  handoff; `embrBootAppEspidfInfoBlock()` reads the bootloader's info block
  from its flash partition.
- Watchdog feeds go to the RTC watchdog the bootloader armed; resets are
  `esp_restart()`.
- Linking wraps `esp_panic_handler()`: a panic is recorded in the mailbox
  (`faultRecorded`, `lastFault` = the faulting address) before ESP-IDF's
  handler prints and restarts, so the bootloader counts crash loops.

API: [`embr_boot_app_espidf`](https://kohsh.github.io/embr/group__embr__boot__app__espidf.html).
