# My Product

A small program on [Embr](https://github.com/kohsh/embr): one task measures, one averages and
reports, one blinks. It runs on six boards and on a computer.

**Copy this folder** to begin a project of your own. Nothing in it refers to where it came from.

## Try it on this computer

You need CMake 3.21 or later and a C and C++ compiler.

```sh
cmake --preset computer          # fetches Embr the first time
cmake --build --preset computer
./build/computer/my_product      # Ctrl+C ends it
```

```
hello
9: average 24 degrees
19: average 24 degrees
```

## Put it on a board

| Preset | Board | What you need | Console (115200 baud) |
| :-- | :-- | :-- | :-- |
| `blackpill` | WeAct Black Pill, STM32F411 | [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) | PA9 sends |
| `weact-g474` | WeAct STM32G474 | the same | PA9 sends |
| `pico2` | Raspberry Pi Pico 2 | the same | GP0 sends |
| `pico2-riscv` | the same, on its RISC-V cores | a RISC-V GCC for `rv32imac` | GP0 sends |
| `esp32p4` | Waveshare ESP32-P4-Pico | [ESP-IDF 5.4](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32p4/get-started/), with `IDF_PATH` set | GPIO37 sends |
| `esp32s3` | Adafruit ESP32-S3 Feather | the same | GPIO39 sends |

```sh
cmake --preset pico2
cmake --build --preset pico2
```

Then write `build/<preset>/my_product.*` to the board:

- **Pico 2:** hold BOOTSEL while plugging it in, and copy `my_product.uf2` to the drive that appears.
- **STM32,** with an ST-Link: `openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "program
  build/blackpill/my_product.elf verify reset exit"` (for the G474 `target/stm32g4x.cfg`).
- **ESP32:** `esptool.py write_flash 0 build/esp32s3/my_product-full.bin`.

The LED blinks once a second, and the console says the same as on the computer.

## What is where

| File | What it is |
| :-- | :-- |
| `src/app.c` | The program. It knows no chip: this is where yours goes |
| `src/board/board.h` | The three things that it wants of a board |
| `src/board/<board>.c` | How that board does them: pins, clocks, the console |
| `src/main.c` | Starts all of it |
| `CMakeLists.txt` | Which version of Embr, which of its modules, which files |

## From here

- **Read a real sensor:** `readSensor()` in `src/app.c`. Pins and buses are in
  [Embr's HAL](https://kohsh.github.io/embr/), with
  [a small program for each](https://github.com/kohsh/embr/tree/main/examples).
- **Another task, a queue, a timer:** [which part for which
  job](https://github.com/kohsh/embr/blob/main/src/os/README.md#which-part-for-which-job).
- **You know another RTOS:** [the calls side by
  side](https://github.com/kohsh/embr/blob/main/docs/topics/os_from_others.md).
- **Another board:** a new file in `src/board/`, and its name in `CMakePresets.json`. For a chip
  that `embr_select_board()` doesn't know, set the variables that it sets
  (`cmake/EmbrProject.cmake` in Embr).
