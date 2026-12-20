# Embr Boot Port: ESP-IDF

**Component** (C11, firmware). Embr Boot on ESP-IDF v5.4 (ESP32-P4,
ESP32-S3), in two places:

- **ESP-IDF's 2nd-stage bootloader** makes the boot decision on every reset.
  `idf/bootloader_components/main` replaces ESP-IDF's bootloader `main`: it
  runs `embrBootMailboxOnReset()`, the button check and `embrBootBoot()`,
  leaves the mailbox and the decision in RTC memory (`handoff.h`), then has
  ESP-IDF load either the app (`ota_0`) or the update-mode app (`factory`).
  `cmake/EmbrEspIdf.cmake` points ESP-IDF's bootloader build at it
  (`EMBR_ESPIDF_EMBR_BOOTLOADER`, on by default).
- **`embr::boot_port_espidf`** serves the apps: Embr Boot's platform
  (`embrBootHal_t`) for the update-mode app's session, chip/clock/button
  primitives, and USB CDC-ACM on the DWC2 OTG controller through
  [`embr::lite_dwc2`](../../../lite/dwc2/README.md) (the P4's high-speed core
  run at full speed, or the S3's full-speed core).

A product describes its board in an `embrBootBsp_t` (`bsp.h`). Layout
addresses are **flash offsets**: the slot is read through ESP-IDF's flash
driver, not a linear XIP window. The port programs and erases only the
layout's state sector and slot. Body addresses must be 64 KB aligned (the
slot header sits 0x200 below an ESP-IDF app partition).

Reset causes come from the chip's reset reason, refined by ESP-IDF's software
reset hint: a panic counts as a lockup, ESP-IDF's task and interrupt
watchdogs as a watchdog. The RTC watchdog ESP-IDF's bootloader arms
(`CONFIG_BOOTLOADER_WDT_*`) stays armed into the app
(`CONFIG_BOOTLOADER_WDT_DISABLE_IN_USER_CODE=y`; otherwise ESP-IDF's startup
turns it off), which feeds it: a hung app is reset and counted as a watchdog
reset.

The handoff lives in ESP-IDF's retained RTC memory, whose CRC the bootloader
settles first thing (`bootloader_common_update_rtc_retain_mem()`): ESP-IDF
zeroes that memory, custom area included, whenever the CRC is invalid. A
changed sdkconfig default reaches a build only once its `sdkconfig` is
deleted (ESP-IDF keeps the values it has).

API: [`embr_boot_port_espidf`](https://kohsh.github.io/embr/group__embr__boot__port__espidf.html).
