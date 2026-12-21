# Embr

*Embedded reuse.* Firmware building blocks for small microcontrollers, and the
host tooling to build, test and update them, free of any one product or
board. A product fetches Embr with CMake, supplies its board's wiring and
memory map, and keeps only its own application code.

- **@ref project_topics**: how Embr works across its modules: versioning,
  digital twins, development, releasing.
- **@ref project_modules**: every module's page, with what it is, what it
  needs and its API.

## Supported Boards

All six reference targets are first-class citizens with HAL/OS backends, Embr
Boot ports, CMake presets, and full Renode digital twins:

| Reference Board | MCU | ISA | HAL / OS |
| :-- | :-- | :-- | :-- |
| WeAct Black Pill (`stm32f411ce_blackpill`) | STM32F411CEU6 | Arm Cortex-M4F | `embr::hal_stm32f4` / `embr::os_freertos` |
| WeAct STM32G474CE (`stm32g474ce_weact`) | STM32G474CEU6 | Arm Cortex-M4F | `embr::hal_stm32g4` / `embr::os_freertos` |
| Raspberry Pi Pico 2, ARM (`rp2350_pico2_arm`) | RP2350 | Arm Cortex-M33 | `embr::hal_rp2350` / `embr::os_freertos` |
| Raspberry Pi Pico 2, RISC-V (`rp2350_pico2_riscv`) | RP2350 | Hazard3 RISC-V | `embr::hal_rp2350` / `embr::os_freertos` |
| Waveshare ESP32-P4-Pico (`esp32p4_pico`) | ESP32-P4 | RISC-V (2 cores) | `embr::hal_espidf` / `embr::os_espidf` |
| Adafruit ESP32-S3 Feather (`esp32s3_feather`) | ESP32-S3 | Xtensa LX7 (2 cores) | `embr::hal_espidf` / `embr::os_espidf` |

Source: [github.com/kohsh/embr](https://github.com/kohsh/embr).
