# Examples

**Example apps** (C11, firmware). One small program per peripheral, the same
`main.c` on every [reference board](../reference/README.md). They are also
Embr's tests: `embr.py` runs the same programs in Renode.

| Example | Shows | Checked from outside the chip |
| :-- | :-- | :-- |
| [`adc`](adc/main.c) | One pin, three pins, a thousand scans in the background, batches that follow each other, cancelling | The voltages: 2.5 V, 0.3 V and one that rises |
| [`bme280`](bme280/main.c) | The BME280 driver at its slowest setting | The sensor's twin measures 23.45 °C, 1013.25 hPa and 55.2 %, and takes 113 ms for it |
| [`blink`](blink/main.c) | GPIO output, the tick and delays | The LED lights ten times, for 50 ms each |
| [`can`](can/main.c) | CAN and, on the STM32G4, CAN FD: both ways, filters, lost frames, bus-off and recovery | Another node on the bus sends, answers and disturbs |
| [`dac`](dac/main.c) | Single values, a 1 kHz sine by DMA, and the next waveform from the callback | Every sample, and when it came |
| [`flash`](flash/main.c) | Erasing, writing and reading the last flash sector; what a region refuses | |
| [`gpio_irq`](gpio_irq/main.c) | Callbacks on rising, falling and both edges of a pin | A wire between two pins |
| [`i2c`](i2c/main.c) | Blocking and interrupt-driven transfers, a bus scan, a missing device, cancelling | The bus clock |
| [`irq_sweep`](irq_sweep/main.c) | An interrupt at every instruction of code that shares data with it | The interrupt comes one instruction later in each round, to the end of the code |
| [`os_cpp`](os_cpp/main.cpp) | The OS interface from C++: a sensor task, a queue, a filter | That the tick goes on before the kernel runs; the pace |
| [`os_contract`](os_contract/main.c) | What the calls of `os` 1.x promise (`legacy.h`): waits, periods, semaphores, queues, a lock with priority inheritance, tasks that end, a stack overflow | Also at a tick rate of 100 Hz (`--tick-hz 100`) |
| [`os_idle`](os_idle/main.c) | Two tasks that mostly wait, and miss no turn | How many instructions the core runs meanwhile |
| [`os_parts`](os_parts/main.c) | What each part of the OS interface promises, case by case: tasks, locks, semaphores, events, queues, streams, pools, work and timers | The same cases run on a computer, under ThreadSanitizer |
| [`os_sleep`](os_sleep/main.c) | The clocks stop whenever no task has anything to do; a pin wakes the chip, too | That the tasks are punctual, and how long the clocks stood still |
| [`os_wait`](os_wait/main.c) | FreeRTOS: a task sleeps during an SPI transfer while another counts | The transfer's length |
| [`reset`](reset/main.c) | The reset call, the watchdog, the reset cause and the chip's number | The program itself comes back up twice, and knows why |
| [`shared_flash`](shared_flash/main.c) | Two FreeRTOS tasks that erase and program the RP2350's flash while others run from it, also with `--cores 2` | What each has written is there, and the others go on |
| [`shared_uart`](shared_uart/main.c) | FreeRTOS tasks sharing a UART, with `EMBR_HAL_THREAD_SAFE` | All 40 lines of four tasks arrive whole |
| [`rng`](rng/main.c) | Random bytes, and what a failing generator leaves: nothing | The generator is made to fail; on the ESP32s, that there was noise for every buffer |
| [`sleep`](sleep/main.c) | The core stops until a timer, a pin or the time wakes it | How many instructions it ran meanwhile; the pin's interrupt comes at every instruction on the way to sleep |
| [`sleep_clocks`](sleep_clocks/main.c) | The clocks stop too | How long it really slept, with the slow clock as slow and as fast as the datasheet allows, and with a late wake-up; that the clocks came back; a pin at every instruction on the way down |
| [`sleep_uart`](sleep_uart/main.c) | A UART wakes the chip | That one byte does, while the clocks stand still, and that the message after it arrives whole |
| [`sleep_off`](sleep_off/main.c) | The chip is off, and the program starts anew each time | That the time, a wake-up pin and a running watchdog's limit are kept to, that the program knows what woke it, and that only what `embr/hal/retained.h` keeps is still there: the twin overwrites the RAM with noise |
| [`sleep_off_sweep`](sleep_off_sweep/main.c) | A pin at any instruction on the way to being off | That it always ends the sleep, or keeps it from beginning. Not on the ESP32s, where ESP-IDF does this |
| [`spi`](spi/main.c) | All four modes, 70 KB both ways by DMA, cancelling, a chain of transfers from the callback | Modes and lengths on the wire |
| [`spi_nor`](spi_nor/main.c) | The NOR flash driver: pages, sectors, blocks, protection | The flash refuses what a real one refuses |
| [`timer`](timer/main.c) | The microsecond clock, a periodic timer and one-shots | The LED turns over 100 times, 1 ms apart, without drifting |
| [`two_cores`](two_cores/main.c) | The RP2350's second core, started without an OS: the mailbox, a spin lock and a doorbell | Both cores' counts add up, and each core gets its own interrupts |
| [`uart_dma`](uart_dma/main.c) | 64 KB at 115200 baud and at 1 Mbaud without a gap, sending meanwhile, short bursts, an overrun, cancelling | Somebody who sends at their own baud rate, ready or not, and checks what comes back and how fast |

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

Two pins are for examples that need a wire between them or a signal from outside
(`support/include/embr/example/loop_pins.h`):

| Board | Out | In |
| :-- | :-- | :-- |
| Black Pill, WeAct STM32G474 | PB12 | PB5 |
| Pico 2 | GP3 | GP2 |
| ESP32-P4-Pico | GPIO21 | GPIO20 |
| ESP32-S3 Feather | GPIO6 | GPIO5 |

The others have their pins in `<name>/pins.h`.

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

## Interrupts at every instruction

Races between a program and its interrupts show only when the interrupt comes at the
wrong instruction. `sweep.h` runs a piece of code again and again while the twin
(`renode/models/EmbrIrqSweep.cs`) raises a pin one instruction later each time, until
the interrupt has been everywhere in it. After each round the example checks that all is
sound.

A sweep that never hits the wrong place would pass too. So `irq_sweep` first
sweeps a counter that both sides change without protection, and fails if no count is lost.

## Add one

1. Write `<name>/main.c`: `embrExampleInit()`, then the peripheral, then
   `embrExamplePass()`. Check each step with `embrExampleRequire()`.
2. If it needs a library, more files or can't run everywhere, say so in
   `<name>/example.cmake` (see `CMakeLists.txt`).
3. Wire what it talks to, and check what the outside saw, in `<name>/twin.py`
   (see `twin_file()` in the runner).
