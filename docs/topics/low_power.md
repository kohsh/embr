# Low Power

How a program sleeps, how deeply, and what it finds when it is awake again. Embr has three
levels, the same on every board, in [`embr/hal/power.h`](../../src/hal/include/embr/hal/power.h):

| Level | What stands still | What goes on | How it goes on |
| :-- | :-- | :-- | :-- |
| `EMBR_HAL_SLEEP_CORE` | the processor | all clocks, all peripherals | after the next interrupt |
| `EMBR_HAL_SLEEP_CLOCKS` | the clocks, too | the RAM keeps its contents; a slow clock counts | where it was, with its tick, timers and time right |
| `EMBR_HAL_SLEEP_OFF` | everything but the always-on part of the chip | a slow clock, the wake-up pins, a few bytes | **with a reset:** the program starts anew |

> **None of this has been measured.** It works in Renode, against each chip's documentation.
> How much current a sleep saves, and how long a real chip takes to wake, nobody has looked
> at yet. A pin that floats or a regulator that stays on can cost more than the sleep saves:
> measure your board. [What to measure](#measuring) says how to help.

## Without an OS

```c
const embrHalWakePin_t     kButton = {.pin = BUTTON, .pull = EMBR_HAL_GPIO_PULL_DOWN, .bHigh = true};
const embrHalSleepConfig_t kSleep  = {
    .deepest     = EMBR_HAL_SLEEP_CLOCKS,
    .wakeAfterMs = 1000U,
    .pPins       = &kButton,
    .pinCount    = 1U,
    .isOver      = hasWork, /* Asked with interrupts off, right before it stops */
};
embrHalSleepResult_t result;
embrHalSleep(&kSleep, &result);
```

Transfers, a running PWM, encoders and USB need their clock and keep the chip at
`EMBR_HAL_SLEEP_CORE` for as long as they do. A driver of your own says the same with
`embrHalSleepAllowAtMost()` and `embrHalSleepRelease()`.

### Waking by a UART

List the UART's RX pin, with `bHigh` false: the first bit of a byte wakes the chip.

```c
embrHalUartStopReceive(&uart.iface);              /* A UART that receives keeps the clocks */
embrHalSleep(&kSleepWithRxPin, &result);
embrHalUartStartReceive(&uart.iface, ring, sizeof ring);
```

**The byte that wakes is lost or wrong**, and so is what follows it until the clocks are back:
`embrHalSleepGetLimits()` says how long that is at most. So the other end sends one byte, waits
for that long, and then says what it has to say. [`sleep_uart`](../../examples/sleep_uart/main.c)
does it. When the chip is off, a UART pin can wake it only if it is one of the wake-up pins in the
table below, and the program then starts anew.

## With FreeRTOS

`embrOsHalPowerStart()` stops the clocks whenever no task has anything to do, and wakes in time
for the next one ([`embr/os_hal/power.h`](../../src/os_hal/include/embr/os_hal/power.h)). On its
own the idle task stops the processor only. Turning the chip off is always the program's own
decision: a task calls `embrHalSleep()` for that.

## Turning the chip off

```c
if (embrHalSystemResetCause() == EMBR_HAL_RESET_WAKE)
{
    embrHalSleepResult_t why;
    embrHalSleepLastWake(&kSleep, &why);          /* The time, or which pin */
    embrHalRetainedLoad(&state, sizeof state);
}
/* ... */
embrHalRetainedSave(&state, sizeof state);
embrHalSleep(&kSleepOff, NULL);                   /* Doesn't return */
```

- **RAM is lost**, also variables that a linker script leaves alone. What the program must know
  goes into [`embr/hal/retained.h`](../../src/hal/include/embr/hal/retained.h): a small block
  with a checksum, which is there again whole or not at all.
- **`embrHalSleep()` only returns if it didn't turn off**: a pin had its level already, or
  something is invalid. An interrupt that comes at the last moment runs first.
- `embrHalSleepCheck()` says beforehand whether a configuration will do.

| | STM32F411 | STM32G474 | RP2350 | ESP32-P4 | ESP32-S3 |
| :-- | :-- | :-- | :-- | :-- | :-- |
| The chip's name for it | Standby | Standby | P1.7 | deep sleep | deep sleep |
| Pins that wake it | PA0, high only | PA0, PC13, PE6, PA2, PC5 | any, up to 4 | GPIO0 to 15 | GPIO0 to 21, all by the same level |
| Bytes kept | 68 | 116 | 20 | 120 | 120 |
| Longest time | a day | a day | 49 days | 49 days | 49 days |
| A watchdog that runs | goes on: `wakeAfterMs` must end before it, or it is refused | the same | is off | stands still | stands still |

On the STM32s the independent watchdog can't be stopped, and Embr Boot starts it. So a program
behind it that wants to be off for longer than the watchdog allows wakes, feeds it, and turns off
again.

## Embr Boot

Every wake-up runs the bootloader. It knows that this is no new start of the app: a wake-up
uses none of a new image's three trials, counts as no crash, and the button that woke the chip
doesn't ask for update mode. The app finds `EMBR_BOOT_RESET_WAKE` in the mailbox, and the HAL's
calls above work as without a bootloader.

The CRC over the whole image takes most of the way back. A product can leave it out after a
sleep with `-DEMBR_BOOT_WAKE_CHECK=header` (or `embrBootConfig_t::bWakeHeaderOnly`):

| | After waking | After any other reset |
| :-- | :-- | :-- |
| `full` (default) | header and body | header and body |
| `header` | the header; the body only if the start before didn't vouch for this very image | header and body |

With `header`, flash that goes bad *during* a sleep is found at the next reset or power-on,
not at the wake-up. A bootloader can't be changed in the field, so decide it once. The
bootloader's information reports it as a capability. On the ESP32s, ESP-IDF's own loader checks
the image again in any case.

## Measuring {#measuring}

With a board and a meter in its supply line, these are worth knowing. Please open an issue with
what you find:

1. The current in [`sleep_clocks`](../../examples/sleep_clocks/main.c)' last three seconds, and
   while [`sleep_off`](../../examples/sleep_off/main.c) is off, with nothing else on the board
   if possible.
2. From the wake-up pin's edge to the first change of an output, with an oscilloscope.
   `embrHalSleepGetLimits()` says what Embr allows for.
3. How far a sleep of a minute is off, at room temperature and warm. `clockErrorPermille` is
   what Embr promises.
