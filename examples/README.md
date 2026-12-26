# Examples

**Example apps** (C11, firmware). One small program per peripheral, the same
`main.c` on every [reference board](../reference/README.md). They are also
Embr's tests: `embr.py` runs the same programs in Renode.

| Example | Shows | Checked from outside the chip |
| :-- | :-- | :-- |
| [`blink`](blink/main.c) | GPIO output, the tick and delays | The LED lights ten times, for 50 ms each |
| [`flash`](flash/main.c) | Erasing, writing and reading the last flash sector; what a region refuses | |
| [`reset`](reset/main.c) | The reset call, the watchdog, the reset cause and the chip's number | The program itself comes back up twice, and knows why |
| [`shared_uart`](shared_uart/main.c) | FreeRTOS tasks sharing a UART, with `EMBR_HAL_THREAD_SAFE` | All 160 lines of four tasks arrive whole |

Each prints to the board's UART at 115200 baud and ends with one line, `PASS` or
`FAIL: <reason>`.

## Run them in Renode

```sh
python3 embr.py --run examples --board rp2350_pico2_arm             # all of them
python3 embr.py --run examples --board esp32p4_pico --example blink
python3 embr.py --run examples --board all --thread-safe            # with EMBR_HAL_THREAD_SAFE
```

The runner ([`embr.renode.examples`](../python/embr/renode/examples.py)) waits
for the verdict, then checks what the program can't see itself. Pins are watched
by `EmbrPinProbe.cs`, which logs every edge with its time.

## Run them on a board

Build the board's preset (`python3 embr.py --build firmware-pico2-arm-release`)
and flash what it leaves in `build/<preset>/examples/`:

| Board | File | How |
| :-- | :-- | :-- |
| Black Pill, WeAct STM32G474 | `embr_example_<name>.bin` | SWD, at `0x08000000` |
| Pico 2 | `embr_example_<name>.uf2` | Hold BOOTSEL and copy it over |
| ESP32-P4-Pico, ESP32-S3 Feather | `embr_example_<name>-full.bin` | `esptool write_flash 0x0` |

An example starts at the beginning of flash and replaces what is there, Embr Boot
included.

| Board | Console (TX, RX) | LED |
| :-- | :-- | :-- |
| Black Pill | PA9, PA10 | PC13 |
| WeAct STM32G474 | PA9, PA10 | PC6 |
| Pico 2 | GP0, GP1 | GP25 |
| ESP32-P4-Pico | GPIO37, GPIO38 | GPIO54 |
| ESP32-S3 Feather | GPIO39, GPIO38 | GPIO13 |

So far the examples have only run in Renode.

## Add one

1. Write `<name>/main.c`: `embrExampleInit()`, then the peripheral, then
   `embrExamplePass()`. Check each step with `embrExampleRequire()`.
2. If it needs a library, more files or can't run everywhere, say so in
   `<name>/example.cmake` (see `CMakeLists.txt`).
3. Wire what it talks to, and check what the outside saw, in `<name>/twin.py`
   (see `twin_file()` in the runner).
