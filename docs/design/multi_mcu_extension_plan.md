# Multi-MCU Architecture & Extension Plan (`embr v2.0.0+`)

**Status:** Implemented: Phase 0 `v2.0.0`, STM32G4 `v2.1.0`, RP2350 `v2.2.0`, ESP-IDF + ESP32-P4 `v2.3.0`, ESP32-S3 `v2.4.0`; the CI board matrix and vendor image checks followed (Section 6.2). The ESP32-S3 runs in Renode (Section 4.4, step 1): its Xtensa core boots the real ROM with `EmbrXtensaEri.cs` emulating RER/WER, so the `qemu-system-xtensa` fallback (step 2) was not needed.  
**Target MCU families:** `STM32G4` (`STM32G474CEU6`) · `RP2350` (ARM Cortex-M33 **and** Hazard3 RISC-V) · `ESP32-P4` (RISC-V) · `ESP32-S3` (Xtensa LX7)  
**Baseline:** `STM32F4` (`STM32F411CEU6`, Embr `v1.9.0`)

This document specifies the framework-level extensions to Embr required to support all four new MCU families (five firmware build targets, including both RP2350 ISAs) as first-class targets alongside `STM32F4`: portable HAL and Embr Boot `2.0.0` generalizations, shared Synopsys DWC2 USB driver extraction, CMake toolchain & SDK recipes, Renode digital-twin models (with QEMU contingency for Xtensa), and `embr.workbench` prerequisite/board support.

---

## 1. Locked Architectural Decisions

| ID | Decision | Rationale |
| :-: | :--- | :--- |
| **M1** | Bump `embr::hal`, `embr::boot_contract`, and `embr::boot_core` cleanly to **`2.0.0`** (triggering repository release **`v2.0.0`**). | Eliminates legacy STM32F4-only assumptions (`uint8_t sectorIndex`, 32-bit-only flash writes, STM32F4 PLL fields, lettered-only GPIO ports) cleanly instead of carrying permanent v1/v2 shims. `embr::boot_protocol` v1 wire framing stays **wire-compatible** with deployed v1 bootloaders. |
| **M2** | Treat RP2350 ARM Cortex-M33 (`rp2350_arm`) and Hazard3 RISC-V (`rp2350_riscv`) as **two distinct firmware targets** with separate board IDs. | Prevents an ARM bootloader from ever accepting a RISC-V `.embr` package (and vice versa), while sharing 95%+ of `hal_rp2350`, `boot_port_rp2350`, PIO encoders, and board pinouts. |
| **M3** | Keep **USB-OTG (`embrHalUsbPcdOps_t`) out of the box** on every target; defer Wi-Fi transports to a separate follow-up plan. | `embr::drv_serial_usb` already implements a portable CDC-ACM stack over `embrHalUsbPcdOps_t` (custom descriptors, serial prefixes, 1200-baud DTR touch, suspend/resume). Implementing the PCD backend per MCU avoids pulling TinyUSB into `drv_serial_usb` and keeps host discovery identical across all five families. |
| **M4** | Share a single **ESP-IDF backend** (`embr::hal_espidf` + `embr::boot_port_espidf`) across ESP32-P4 and ESP32-S3, using an ESP-IDF **`factory` recovery partition** running `embr::boot_core`. | Reuses ESP-IDF's verified ROM/MMU/flash-cache/FreeRTOS SMP bring-up while exposing the exact same Embr Boot wire protocol, Ed25519 `.embr` packages, 1200-baud touch, and `DeviceUpdater` flow to host apps. |
| **M5** | **Renode first** for STM32G4, RP2350 (ARM & RISC-V), and ESP32-P4; **spike Renode Xtensa** for ESP32-S3 with **Espressif `qemu-system-xtensa`** integrated behind `embr.e2e` / `embr.emulator` as the approved Tier 5 fallback. | Renode's Cortex-M4/M33 and RISC-V32 CPU cores are mature; Xtensa LX7 SMP + ESP-IDF ROM assumptions carry known risk, so having a clean `embr.e2e` emulator abstraction avoids blocking CI on Xtensa tlib gaps. |
| **M6** | **Simulation-first, zero-hardware automated gates:** every MCU phase must be fully verifiable end-to-end without physical boards attached. | Implementation and CI run autonomously against Renode (and QEMU fallback for Xtensa), host fault-injection suites, and vendor binary validators (`picotool info`, `esptool image_info`). Physical bench checks are tracked separately as post-delivery bring-up rather than blocking phase completion. |

---

## 2. Module & Target Architecture

```mermaid
flowchart TB
    subgraph portable ["Portable Embr Modules (Unchanged Above HAL/OS/Boot Contracts)"]
        codec["embr::codec"]
        drv["embr::drv_* (led, backlight, encoder, st7789, serial_uart, serial_usb)"]
        hal["embr::hal (2.0.0)"]
        os["embr::os + embr::os_freertos"]
        boot["embr::boot_contract (2.0.0) · boot_core (2.0.0) · boot_protocol · boot_image · boot_app"]
        dwc2["embr::lite_dwc2 (Shared Synopsys DWC2 USB Device Driver)"]
    end

    subgraph backends ["MCU Backends"]
        f4["stm32f4: hal_stm32f4 · lite_stm32f4 · boot_port_stm32f4 · board_stm32f411ce_blackpill"]
        g4["stm32g4: hal_stm32g4 · lite_stm32g4 · boot_port_stm32g4 · board_stm32g474ce_weact"]
        rp["rp2350: hal_rp2350 · lite_rp2350 · boot_port_rp2350 · board_rp2350_pico2 (ARM &amp; RISC-V)"]
        esp["espidf: hal_espidf · boot_port_espidf · board_esp32p4_pico · board_esp32s3_feather"]
    end

    drv --> hal & os
    f4 & g4 & rp & esp --> hal
    f4 & esp --> dwc2
    f4 & g4 & rp & esp --> boot
```

---

## 3. Phase 0 — `v2.0.0` Core Generalizations

All Phase 0 changes must pass Embr's full gate (including `stm32f411ce_blackpill` `renode-boot` and `versioning`) before any new MCU backend is merged.

### 3.1 `embr::hal` 2.0.0 Generalizations (`src/hal/include/embr/hal/`)
- **`gpio.h`:** Extend `embrHalGpioPort_t` with `EMBR_HAL_GPIO_PORT_FLAT` so flat-numbered MCUs (`GP0..GP47` on RP2350, `GPIO0..GPIO54` on ESP32-S3/P4) pass pin numbers directly in `uint8_t pin` while STM32 ports continue using `EMBR_HAL_GPIO_PORT_A..H` + `pin` `0..15`.
- **`system.h`:** Replace STM32F4-specific PLL divider fields in `embrHalClockConfig_t` with:
  - `uint32_t sysClkHz` (target system clock)
  - `const void *pBackendConfig` (points to backend-owned `embrHalStm32ClockConfig_t`, `NULL` for RP2350/ESP-IDF default PLL setup)
- **`quad_timer.h`, `pwm.h`, `spi.h`, `uart.h`, `usb_pcd.h`:**
  - Verify `EMBR_HAL_*_STORAGE_SIZE` accommodates STM32G4 (larger `DMAMUX` HAL handles), RP2350 (PIO state machine + DPRAM state), and ESP-IDF (`spi_device_handle_t`, `pcnt_unit_handle_t`, `ledc_channel_t`) with `static_assert` in every backend.
  - Ensure `embrHalUsbPcdOps_t::getDeviceUid(pCtx, uint32_t uidOut[3])` works uniformly (STM32 96-bit `UID_BASE`, RP2350 64-bit QSPI unique ID zero-extended/hashed to 96 bits, ESP32 48-bit eFuse MAC expanded deterministically).

### 3.2 `embr::boot_contract` 2.0.0 & `embr::boot_core` 2.0.0
Today's `bl_hal.h` assumes `uint8_t sectorIndex` (max 255), 32-bit flash programming, and STM32F4-specific `optionBytes`:
- **32-bit erase unit indexing:** Change `flashEraseStart(void *pCtx, uint32_t eraseUnitIndex)` and `embrBootLayout_t` sector/page descriptors so STM32G4 (256 × 2 KB pages) and 4–32 MB QSPI flash (1024–8192 × 4 KB sectors) are represented without truncation.
- **Granule-aware flash programming:**
  - Replace `flashProgramWord(pCtx, address, value)` with:
    `bool (*flashProgram)(void *pCtx, uint32_t address, const uint8_t *pData, size_t len);`
  - Add `uint16_t programGranuleBytes` to `embrBootLayout_t` (`4` on STM32F4, `8` on STM32G4 64-bit ECC, `256` on RP2350/ESP32 QSPI).
  - Buffer incoming write chunks in `bl_session.c` to `programGranuleBytes` boundaries (padding the final partial granule with `0xFF`).
- **Strided write-once state words (`slot_layout.h`):**
  - Parameterize state-word stride via `embrBootLayout_t::stateWordStride` (`4` bytes on STM32F4 to preserve existing F411 flash layouts; `8` bytes on STM32G4 so each state transition programs one 64-bit ECC double-word cleanly without PGSERR; `256` bytes on QSPI flash inside a dedicated 4 KB state sector so each state write programs a fresh NOR page).
- **Portable `optionBytes` flags:** Keep `INFO` offset 60 wire-compatible for STM32F4 (`WRP`, `BOR_LEV`, `RDP`), while defining portable protection summary bits for non-F4 ports in `bl_protocol.h` (optional TLV or capability bit in `INFO`).
- **Expanded host simulator & power-cut tests (`src/boot/tests/`):** Parameterize `SimFlash` and `PowerCut.X01..X04` over `programGranuleBytes = {4, 8, 256}` and ECC double-write fault checking (writing a non-erased 8-byte ECC line must fail in `SimFlash`, catching any accidental double-program before hardware).

### 3.3 Shared Synopsys DWC2 Driver (`embr::lite_dwc2`)
- Extract the register-level DWC2 USB device driver out of `src/lite/stm32f4/` into `src/lite/dwc2/` (`embr::lite_dwc2`), configured by a small struct: `uintptr_t baseAddr`, `uint16_t rxFifoWords`, `uint16_t txFifoWords[4]`, `bool bInternalPhy`, `bool bHighSpeedCore`.
- Provide a shared `embrHalUsbPcd` implementation on top of `embr::lite_dwc2` used by `hal_stm32f4`, `hal_espidf` (ESP32-S3 @ `0x60080000`, ESP32-P4 @ `0x50000000`), and their bootloader ports.

### 3.4 Shared Renode USB Host Server (`EmbrUsbHostServer.cs`)
- Factor the TCP command/data server (`state`, `open`, `close`, `suspend`, `resume`, `touch`, `reset`, `powercycle`), CDC-ACM enumeration sequencing, and latest-writer-wins data port semantics out of `renode/models/EmbrUsbOtgFs.cs` into a shared base/helper class `renode/models/EmbrUsbHostServer.cs`.
- Parameterize `EmbrUsbOtgFs.cs` by DWC2 register base address so it works directly on STM32F4, ESP32-P4, and ESP32-S3, while `EmbrStm32UsbFs.cs` (G4) and `EmbrRp2350Usb.cs` (RP2350) only implement their peripheral register blocks on top of `EmbrUsbHostServer.cs`.

### 3.5 CMake Toolchain & Backend Dispatch (`cmake/`)
Refactor `cmake/EmbrFirmwareTarget.cmake` into modular backend handlers:
- `EmbrArmToolchain.cmake` — Arm GNU Toolchain `13.2.rel1` (STM32F4, STM32G4, RP2350 ARM)
- `EmbrRiscvToolchain.cmake` — `riscv32-unknown-elf-gcc` / xPack RISC-V GCC (RP2350 Hazard3 RISC-V)
- `EmbrStm32.cmake` — `stm32-cmake` dispatch for `stm32/f4` and `stm32/g4`
- `EmbrPicoSdk.cmake` — `FetchContent` `pico-sdk` 2.x, `PICO_PLATFORM` (`rp2350-arm-s` / `rp2350-riscv`), `pico_generate_pio_header`, `picotool` UF2 generation
- `EmbrEspIdf.cmake` — discovers `$IDF_PATH` or repo-local `.espidf/`, selects `IDF_TARGET` (`esp32p4` / `esp32s3`), registers Embr & consumer libraries as CMake/IDF components while applying `EmbrWarnings.cmake` strictly to first-party sources only
- `EmbrBootApp.cmake` — extends `embr_boot_app_link()` and `embr_boot_app_package()` for G4 linker scripts, RP2350 XIP slot scripts + `.uf2` output, and ESP-IDF `partitions.csv` + merged `-full.bin`

---

## 4. Per-MCU Backend Specifications

### 4.1 Phase 1 — `STM32G4` (`STM32G474CEU6`, WeAct Core Board)
- **HAL (`src/hal/stm32g4/`):** Clone & adapt `hal_stm32f4` onto STM32CubeG4 (`RCC` 170 MHz PLL + HSI48/CRS for USB, `DMAMUX1` for SPI TX DMA, `TIM2/3/4` quadrature + PWM, `USART1`, `HAL_PCD` with `HAL_PCDEx_PMAConfig()`).
- **Lite & Boot (`src/lite/stm32g4/`, `src/boot/port/stm32g4/`, `stm32g4_display/`, `src/boot/app/stm32g4/`):**
  - 64-bit double-word ECC flash programming (`FLASH->CR.PG` + wait `BSY` + clear `EOP`/`PGSERR`/`PGAERR`), 2 KB page erase (`PER` + `PNB` 0..255), option-byte WRP/BOR setup (`WRP1AR`/`WRP1BR` protecting pages 0–23 = 48 KB bootloader).
  - Bare-metal PMA `USB_FS` device driver (512/1024-byte packet buffer SRAM) feeding `embr::boot_core`.
- **Bare Board (`src/board/stm32g474ce_weact/`):** Startup assembly, vector table, HardFault mailbox hook, `syscalls.c`/`sysmem.c`.
- **Renode (`renode/`):**
  - `boards/stm32g474ce_weact.repl`, `embr_stm32g474.resc`, `embr_stm32g474_usb.resc`
  - `models/EmbrStm32G4Flash.cs`: 256 × 2 KB pages, asynchronous erase polls, strict 64-bit ECC program validation (raises `PGSERR` on non-erased double-word overwrite), WRP/BOR option bytes.
  - `models/EmbrStm32UsbFs.cs`: STM32 PMA `USB_FS` controller over `EmbrUsbHostServer.cs`.
- **Python tooling:** Extend `python/embr/boot/install_bootloader.py` with `--mcu stm32g4` (`target/stm32g4x.cfg`, G4 option-byte sequence) and `python/embr/renode/boot_e2e.py` to run E1–E9 on `stm32g474ce_weact`.

### 4.2 Phase 2 — `RP2350` (`rp2350_arm` & `rp2350_riscv`, Pico 2 / WeAct RP2350A)
- **HAL (`src/hal/rp2350/`):**
  - `gpio.c` (`hardware_gpio`), `pwm.c` (`hardware_pwm`), `spi.c` (`hardware_spi` + `hardware_dma` IRQ), `uart.c` (`hardware_uart`), `timebase.c` (`hardware_timer`), `system.c` (150 MHz PLL + `hardware_watchdog`).
  - `quad_timer.c` + `quadrature_encoder.pio`: ~30-instruction PIO hardware quadrature decoder supporting up to 4 encoders on any adjacent GPIO pairs, zero CPU overhead.
  - `usb_pcd.c`: direct register driver over `usbctrl_hw` + 4 KB `usbctrl_dpram` implementing `embrHalUsbPcdOps_t` (populates `getDeviceUid()` via `flash_get_unique_id()`).
- **OS (`src/os/freertos/`):** Automatic port selection (`RP2350_ARM_NTZ` for `rp2350_arm`, `RP2350_RISC-V` for `rp2350_riscv`).
- **Bare Board & Boot (`src/board/rp2350_pico2/`, `src/boot/port/rp2350/`, `rp2350_display/`, `src/boot/app/rp2350/`):**
  - Flash layout (4 MB QSPI mapped at `0x10000000`):
    - `0x10000000..0x1000FFFF` (64 KB): Embr Boot (`PICOBIN` `IMAGE_DEF` block + bootloader + info block at `0x10000200`)
    - `0x10010000..0x10010FFF` (4 KB): Dedicated app-slot state sector (256-byte strided state words)
    - `0x10011000..0x103FFFFF`: App slot (header at `0x10011000`, vector table/entry at `0x10011100`)
  - Mailbox lives in `watchdog_hw->scratch[]` + top 64 bytes of SRAM (`NOINIT`).
  - Flash erase/program routines placed in SRAM (`__not_in_flash_func`) with interrupts masked and XIP flushed (`flash_range_erase` / `flash_range_program` or direct ROM flash calls) — stepping one 4 KB sector per `embrBootSessionPoll()` so USB `STATUS` keeps answering!
  - `python/embr/boot/full_image.py`: add UF2 output (`--uf2`) alongside Intel HEX so users can install the bootloader+app via `BOOTSEL` drag-and-drop without an SWD probe (while also supporting OpenOCD `target/rp2350.cfg`).
- **Renode (`renode/`):**
  - `boards/rp2350_pico2_arm.repl` (`cortex-m33`) and `boards/rp2350_pico2_riscv.repl` (`RiscV32`, RV32IMAC), sharing common peripheral includes.
  - `models/EmbrRp2350Flash.cs` (QSPI 4 KB erase + 256-byte page program enforcement), `models/EmbrRp2350Usb.cs` (DPRAM USB controller over `EmbrUsbHostServer.cs`), `models/EmbrRp2350PioEncoder.cs` (maps `EmbrQuadEncoder.cs` counts into the PIO RX FIFO / counter register).
  - Run `embr.renode.boot_e2e` (E1–E9) for **both** `rp2350_arm` and `rp2350_riscv`!

### 4.3 Phase 3 — Shared ESP-IDF Layer (`embr::hal_espidf`) + `ESP32-P4` (RISC-V)
- **HAL (`src/hal/espidf/`):** Single portable backend covering both ESP32-P4 and ESP32-S3:
  - `gpio.c` (`driver/gpio`), `pwm.c` (`driver/ledc`), `quad_timer.c` (`driver/pulse_cnt` hardware PCNT quadrature with glitch filter), `spi.c` (`driver/spi_master` + GDMA async TX callback), `uart.c` (`driver/uart`), `timebase.c` (`esp_timer`), `system.c` (`esp_task_wdt` + `esp_efuse_mac_get_default`).
  - `usb_pcd_dwc2.c`: binds `embr::lite_dwc2` (ESP32-P4 DWC2 @ `0x50000000`, FS PHY init via `esp_private/usb_phy.h` + `esp_intr_alloc`) directly to `embrHalUsbPcdOps_t`.
- **OS (`src/os/espidf/`):** Thin adapter mapping `embrOs_*` onto ESP-IDF's built-in FreeRTOS SMP APIs.
- **Boot (`src/boot/port/espidf/`, `espidf_display/`, `src/boot/app/espidf/`):**
  - Partition scheme (standard ESP-IDF 2nd-stage bootloader at `0x2000`):
    - `otadata` (8 KB), `nvs` (16 KB), `bl_state` (4 KB — Embr Boot strided state words), `bl_info` (4 KB — Embr Boot info block)
    - `factory` (~256 KB): Embr Boot update-mode image (links `embr::boot_core` + `embr::lite_dwc2`, advertises `<bootloaderSerialPrefix><UID>` over USB-OTG, verifies Ed25519 `.embr` packages, writes `ota_0` via `esp_partition_erase_range`/`esp_partition_write`, switches `otadata` to `ota_0`, resets)
    - `ota_0` (2 MB): Product app slot (256-byte `.embr` header prefix or companion header + ESP-IDF app image; confirms itself via `embrBootAppConfirm()` -> writes `CONFIRMED` in `bl_state` + `esp_ota_mark_app_valid_cancel_rollback()`)
  - `RTC_NOINIT_ATTR` mailbox + `esp_reset_reason()` integration; 1200-baud touch writes `ENTER_UPDATE` to mailbox, calls `esp_ota_set_boot_partition(factory)`, and restarts.
  - `python/embr/boot/install_esp.py`: merges ESP-IDF 2nd-stage bootloader + partition table + `factory` Embr Boot + signed `ota_0` into `-full.bin` and flashes via `esptool`.
- **Renode (`renode/`):**
  - `boards/esp32p4_pico.repl` (`RiscV32` RV32IMAFC, PLIC, UART0, GPSPI+GDMA, LEDC, `EmbrEspPcnt.cs`, `EmbrEspFlash.cs`, and **reused `EmbrUsbOtgFs.cs`** at `0x50000000`).
  - Run `embr.renode.boot_e2e` (E1–E9) on `esp32p4_pico`.

### 4.4 Phase 4 — `ESP32-S3` (Xtensa LX7)
- Reuses `src/hal/espidf/`, `src/os/espidf/`, `src/lite/dwc2/`, and `src/boot/port/espidf/` verbatim.
- Only delta in `embr`:
  - `IDF_TARGET=esp32s3` in `EmbrEspIdf.cmake` (`xtensa-esp-elf-gcc`).
  - DWC2 base address `0x60080000` + internal FS PHY setup in `usb_pcd_dwc2.c`.
  - `src/board/esp32s3_feather/`: board descriptor + partition map.
- **Emulation (Decision M5):**
  1. Spike `renode/boards/esp32s3_feather.repl` using Renode's `Xtensa` CPU + `EmbrUsbOtgFs.cs` (`0x60080000`) + `EmbrEspPcnt.cs` + `EmbrEspFlash.cs`.
  2. If ESP-IDF's Xtensa LX7 SMP/ROM boot hits Renode tlib gaps, add a clean `EmulatorBackend` protocol in `python/embr/e2e.py` / `python/embr/emulator.py` backed by Espressif's **`qemu-system-xtensa`** (`-machine esp32s3`), bridging SPI/display/encoder/USB-CDC sockets to `EmbrPanelBridge` / `embr::sim_panel` so E1–E9 and product E2E remain deterministic in CI.

---

## 5. `embr.workbench` Extensions (`python/embr/workbench/`)

- **`prereqs.py` & `tools.py`:** Add first-class `PrereqSpec` entries and isolated repo-local installers (matching `.emsdk/`):
  - `riscv-gcc`: `riscv32-unknown-elf-gcc` (installed into `.tools/riscv-gcc/` or via Homebrew/apt)
  - `picotool`: optional/auto-discovered for RP2350 `.uf2` generation & flashing
  - `esp-idf`: pinned ESP-IDF v5.4.x + `esptool` + `xtensa-esp-elf-gcc` + `riscv32-esp-elf-gcc` installed into `.espidf/` (zero global shell pollution)
  - `qemu-esp` *(optional, if ESP32-S3 uses the QEMU fallback)*
- **`config.py` & `app.py`:**
  - Add optional `boards: tuple[BoardPresetSpec, ...]` to `WorkbenchConfig` and a `--board <name>` CLI flag + interactive **`m` (Switch Board)** hotkey in `WorkbenchApp`.
  - Header bar displays active presets + active board (`host-debug | firmware-pico2-arm-debug [rp2350_pico2_arm]`).
  - `packs/cmake.py`: automatically resolves active board's firmware preset and exposes `--build firmware-all`.

---

## 6. Verification, Sim-to-Silicon Hardening & Release Sequencing in Embr

All phases are gated strictly on **automated, zero-hardware verification** so the entire plan can be implemented and validated before physical boards are on hand.

### 6.1 Sim-to-Silicon Fidelity Rules (Mandatory for Every New Backend)
Because bring-up happens in simulation first, every Renode/QEMU model and build pipeline must enforce hardware constraints rather than stubbing them away:
- **Strict flash & ECC modeling:**
  - `EmbrStm32G4Flash.cs` must enforce 64-bit aligned double-word programming and raise `PGSERR` on any write to a non-erased (`!= 0xFFFFFFFFFFFFFFFF`) double-word.
  - `EmbrRp2350Flash.cs` and `EmbrEspFlash.cs` must enforce 4 KB sector erase, 256-byte page programming, and fail on unaligned writes or out-of-range accesses; RP2350 must verify flash routines execute from SRAM rather than XIP flash.
- **Real USB descriptor & protocol inspection:**
  - `EmbrUsbHostServer.cs` (shared by `EmbrUsbOtgFs.cs`, `EmbrStm32UsbFs.cs`, and `EmbrRp2350Usb.cs`) must capture and assert the actual USB Device/Config/String descriptors served by firmware (VID/PID, product string, `<prefix><UID>` serial string derived from `getDeviceUid()`, CDC-ACM `SET_LINE_CODING` 1200-baud + DTR deassert touch, and bus suspend/resume).
- **ROM & binary structural validation (catching what emulators skip):**
  - **STM32 F4/G4:** verify ELF vector table alignment, `.embr` header CRC + Ed25519 signature, non-overlapping flash map, and option-byte WRP page range math.
  - **RP2350 (ARM & RISC-V):** run `picotool info -a` on built `.elf` and `.uf2` artifacts in CI to assert valid `PICOBIN` `IMAGE_DEF` metadata with the exact expected architecture (`ARM-S` vs `RISC-V`) and flash addresses.
  - **ESP32-P4 & ESP32-S3:** run `esptool image_info` and `gen_esp32part.py` validation on built bootloader, `factory`, `ota_0`, and `-full.bin` images to verify chip ID, entry point, SHA-256 append digest, and partition alignment.
- **Static register & pinmux assertions:** every board package includes compile-time `_Static_assert` checks for `EMBR_HAL_*_STORAGE_SIZE`, flash slot boundaries, and conflict-free GPIO assignments (no strapping/USB/flash pin collisions).

### 6.2 First-Class Testing Infrastructure Parity (`embr`)
Every new MCU target (`stm32g474ce_weact`, `rp2350_pico2_arm`, `rp2350_pico2_riscv`, `esp32p4_pico`, `esp32s3_feather`) must achieve full parity with `stm32f411ce_blackpill` across every Embr testing layer:

| Testing Layer | Scope Required for Every New MCU Target |
| :--- | :--- |
| **Reference Board & Boot Test Apps (`reference/`)** | Dedicated `reference/<board>_bsp/` + parameterized `reference/boot/{bootloader,test_app}` building `embr_reference_bootloader.elf` and every reference test app (`good`, `crash`, `unconfirmed`) across `debug`, `release`, and `debug (Ninja)`. |
| **Host Unit & Fault Suites (`ctest`)** | `embr_boot_tests` (`SimFlash` + `PowerCut.X01..X04`) parameterized over all flash geometries (`4`/`8`/`256`-byte granules, strict G4 ECC double-write `PGSERR`, QSPI strided state sector, ESP-IDF `factory`/`ota_0` semantics); `embr_drv_tests` covering `lite_dwc2`, flat GPIO ports, and backend-neutral clock config. |
| **Python Boot & Workbench Tests (`BootTools.Python`, `embr.workbench`)** | Unit tests covering `full_image.py` (Intel HEX, UF2, ESP `-full.bin`), `install_bootloader.py` (`stm32f4`, `stm32g4`, `rp2350`), `install_esp.py` (`esp32p4`, `esp32s3`) `--dry-run` generation, and `embr.workbench` `--board` selection + new toolchain prereqs. |
| **Tier 5 Emulator Boot E2E (`python/embr/renode/boot_e2e.py`)** | First-class `--board <board>` and `--board all` flags (`embr.py --run renode-boot --board <board>`) running the full **E1–E9** suite on every MCU target (Renode for F4/G4/RP2350-ARM/RP2350-RISC-V/ESP32-P4; Renode or `qemu-system-xtensa` adapter for ESP32-S3). |
| **CI Reusable Workflows (`.github/workflows/`)** | Parameterize `_reusable-firmware.yml` (`board`, `debug` + `release` + `debug Ninja` + binary/ROM validation) and `_reusable-renode.yml` (`board`, full E1–E9). `ci-ubuntu.yml` runs the full board matrix on every PR; `ci-macos.yml` and `ci-windows.yml` keep fast `stm32f4` on PRs and run the full matrix on `main` and nightly schedules. |
| **Quality & Versioning Gates (`embr.py --run gate`)** | `format-check`, `lint` (`clang-tidy`), `docs` (0 warnings), `since`, and `versioning` (`api_diff.py`, `min_builds.py`) cover every new backend cleanly — `2.0.0` for Phase 0, then minor bumps (`2.1.0` G4, `2.2.0` RP2350, `2.3.0` ESP-IDF/P4, `2.4.0` ESP32-S3). |
