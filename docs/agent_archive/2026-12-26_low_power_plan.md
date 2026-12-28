# Low-Power Plan

**Status:** done (2026-12-28), with Embr 4.0.0 (stages 0 to 8 and 10) and 4.0.1 (stage 9). In
Renode only: neither the current nor the time to wake has been measured. The guide is
[`low_power.md`](../topics/low_power.md), which also says what to measure.

One interface for the sleep modes that stop more than the core, on every chip Embr
supports. A program says how deep it may sleep, for how long, and what may wake it. It
never names STOP1, DORMANT or light sleep.

The facts were checked in the manuals (stage 0, 2026-12-26). Page numbers are those of
the RP2350 datasheet built 2026-11-19, RM0383 Rev 4 and its datasheet for the F411, RM0440
and DS12288 Rev 6 for the G474. ESP-IDF's behaviour was read in its source, v5.4.5.

## Contents

- [Today](#today)
- [Decisions](#decisions)
- [Goals](#goals)
- [The three levels](#the-three-levels)
- [What each chip offers](#what-each-chip-offers)
- [The interface](#the-interface)
- [Who may veto a sleep](#who-may-veto-a-sleep)
- [Falling asleep and waking](#falling-asleep-and-waking)
- [Waking by reset](#waking-by-reset)
- [The watchdog](#the-watchdog)
- [Under an OS](#under-an-os)
- [Each backend](#each-backend)
- [Twins](#twins)
- [Tests](#tests)
- [Stages](#stages)
- [Risks](#risks)

## Today

`embrHalSleepUntil()` (`embr/hal/sleep.h`, 3.0.0) stops the core between interrupts.
Clocks and peripherals go on, and the 1 kHz tick wakes it every millisecond. That saves
the core's share and nothing else.

- On FreeRTOS the idle task stops the core until the next interrupt (`os_freertos` 1.1.0).
  `configUSE_TICKLESS_IDLE` is 0, so that is at most a millisecond. ESP-IDF's idle task waits for interrupts, with `CONFIG_PM_ENABLE` off.
- The twins model almost none of it: on the G474, PWR is a stub and the RTC only a tag;
  the RP2350's XOSC and POWMAN and the P4's PMU have no sleep.

## Decisions

| Question | Decision |
| :-- | :-- |
| Measuring current | Not planned. Everything is tested in Renode and on the host, and the documentation says that no saving has been confirmed |
| Default when an OS is idle | `CORE`: only the processor stops. Stopping the clocks is one call |
| Embr Boot's check after waking from `OFF` | Each product chooses at build time. The full check is the default |
| Order | The faults in `embr::os` (stage 1 of the [OS interface plan](2026-12-26_os_interface_plan.md)), then stages 0 to 3 here, then stages 2 to 5 there, then the rest |

## Goals

1. The same program sleeps on all five chips, at the depth each can offer.
2. A sleep never loses a byte, a wake-up, or time that the program can see.
3. A mode the chip lacks, or a pin that can't wake it, is refused with a status before
   anything is turned off.
4. What isn't used costs nothing: no flash, no RAM, no branch in an interrupt.
5. No claim about current. A twin can prove the order of events, never the saving, and
   nobody measures one here. The documentation says so wherever it names a level.

Out of scope: changing the clock speed at run time, radio power modes, and the
co-processors (ULP, LP core). The interface leaves room for them.

## The three levels

A level is a promise to the program, not a vendor's mode.

| Level | Stops | Survives | Goes on at | Woken by |
| :-- | :-- | :-- | :-- | :-- |
| `EMBR_HAL_SLEEP_CORE` | the core | everything | the next line | any interrupt |
| `EMBR_HAL_SLEEP_CLOCKS` | the core, the fast clocks, most peripherals | RAM, pin levels, peripheral settings | the next line | a time, chosen pins, a UART where the chip can |
| `EMBR_HAL_SLEEP_OFF` | nearly everything | only [retained memory](#waking-by-reset) | `main()`, after a reset | a time, chosen pins |

`CORE` is today's `embrHalSleepUntil()`; it stays the simplest call and doesn't change.

Between `CLOCKS` and `OFF`, vendors have variants that trade wake-up time against
current: which regulator, whether flash is off, which RAM banks stay on. They are a
setting of the level (`latency`, below), not levels of their own. Otherwise every program
would need a table of chips again.

## What each chip offers

| | STM32F411 | STM32G474 | RP2350 | ESP32-P4 | ESP32-S3 |
| :-- | :-- | :-- | :-- | :-- | :-- |
| `CLOCKS` | STOP | STOP0, STOP1 | DORMANT | light sleep | light sleep |
| ...faster or lower | main or low-power regulator, flash off | STOP0 or STOP1 | clocks gated in sleep, or DORMANT | power domains kept or off | same |
| `OFF` | STANDBY | STANDBY, SHUTDOWN | POWMAN, switched core off | deep sleep | deep sleep |
| Time to wake it | RTC wake-up timer | RTC wake-up timer | the always-on timer in POWMAN, 1 ms | RTC timer | RTC timer |
| Pins, `CLOCKS` | any, one per line number | any, one per line number | any | any | any |
| Pins, `OFF` | WKUP1 (PA0) | 5 WKUP pins | any 4 | 16 | 22 RTC pins |
| Survives `OFF` | 80 bytes of backup registers | 128 bytes; 16 KB of SRAM2 if kept on | either 256 KB bank of SRAM; POWMAN scratch | LP memory | RTC memory |
| Clock while asleep | LSI or LSE | LSI or LSE | LPOSC or XOSC | RC or 32 kHz crystal | same |
| After `CLOCKS` | runs on HSI: PLL and bus clocks must be set again | same | the oscillator restarts; PLLs must be set again | ESP-IDF does it | ESP-IDF does it |

Two consequences for a portable program:

- **80 bytes** is what it may count on keeping through `OFF`. More is a question the
  program asks (`embrHalRetainedSize()`).
- **The slow clocks are worse than one would think,** so they have to be measured.

| Slow clock | Nominal | Real | Where |
| :-- | :-- | :-- | :-- |
| STM32F411 LSI | 32 kHz | 17 to 47 kHz | datasheet p. 88 |
| STM32G474 LSI | 32 kHz | 29.5 to 34 kHz | datasheet p. 122 |
| RP2350 LPOSC | 32.768 kHz | ±20 % untrimmed, ±1.5 % trimmed | p. 521 |
| ESP32 RC | 136 kHz | ESP-IDF calibrates it for each sleep | `sleep_modes.c` |

Uncalibrated, a minute on the F411 lasts between 41 seconds and nearly two minutes.
**So measuring the slow clock against the crystal is part of the first version** and not a
refinement. The hardware is made for it: LSI goes to TIM5's channel 4 inside the F411
(RM0383 p. 101) and to TIM5 or TIM16 inside the G474 (RM0440 p. 283 f.), the RP2350 has a
frequency counter, and ESP-IDF does it. The result is kept, and measured again when it is
older than a set time, as temperature moves it. With a 32 kHz crystal none of this is
needed. `embrHalSleepGetLimits()` reports what remains.

## The interface

A new header, `embr/hal/power.h`, and module `power`. Nothing in 3.0 changes, so this is
a minor version of `hal`.

```c
typedef enum { EMBR_HAL_SLEEP_CORE, EMBR_HAL_SLEEP_CLOCKS, EMBR_HAL_SLEEP_OFF } embrHalSleepLevel_t;

/** What woke the chip; several may be set. */
#define EMBR_HAL_WAKE_TIME (1UL << 0)
#define EMBR_HAL_WAKE_PIN  (1UL << 1)
#define EMBR_HAL_WAKE_UART (1UL << 2)
#define EMBR_HAL_WAKE_IRQ  (1UL << 3) /* anything else, at CORE */

typedef struct embrHalWakePin
{
    embrHalPin_t      pin;
    embrHalGpioPull_t pull;  /* held while asleep where the chip can */
    bool              bHigh; /* the level that wakes; levels, not edges: see below */
} embrHalWakePin_t;

typedef struct embrHalSleepConfig
{
    embrHalSleepLevel_t     deepest;      /* never deeper than this */
    uint32_t                wakeAfterMs;  /* 0: no time */
    const embrHalWakePin_t *pPins;
    uint8_t                 pinCount;
    uint32_t                maxLatencyUs; /* longest wake-up that is all right; 0: any */
    const void             *pBackend;     /* RTC clock source, domains to keep, ... */
} embrHalSleepConfig_t;

typedef struct embrHalSleepResult
{
    embrHalSleepLevel_t level;    /* how deep it really was */
    uint32_t            wokenBy;  /* EMBR_HAL_WAKE_* */
    uint32_t            pins;     /* bit n: pPins[n] */
    uint32_t            sleptMs;  /* by the clock that ran meanwhile */
} embrHalSleepResult_t;

/* Checks the config against the chip, without sleeping. */
embrHalStatus_t embrHalSleepCheck(const embrHalSleepConfig_t *pCfg);

/* Sleeps once. At OFF it doesn't return when it succeeds. */
embrHalStatus_t embrHalSleep(const embrHalSleepConfig_t *pCfg, embrHalSleepResult_t *pResult);

/* What this chip can do at a level: least useful time, latency, exactness of the clock. */
bool embrHalSleepGetLimits(embrHalSleepLevel_t level, embrHalSleepLimits_t *pLimits);
bool embrHalSleepPinCanWake(embrHalPin_t pin, embrHalSleepLevel_t level);
```

Choices behind it:

- **`deepest`, not "the level".** `embrHalSleep()` goes as deep as it may, given vetoes,
  the wake sources and `maxLatencyUs`. The result says how deep that was. A program that
  needs exactly `OFF` compares, or asks `embrHalSleepCheck()` first.
- **Levels wake, not edges.** The ESP32's light sleep looks at a level. An edge that comes
  just before the clocks stop would be lost; a level is still there. A pin that has its
  waking level already returns at once. Where the hardware takes edges (EXTI on STM32, the
  F411's WKUP pin), the backend arms the edge first and then reads the level.
- **The F411 leaves `OFF` on a rising edge of PA0 only** (RM0383 p. 82). A config that asks
  for a low level there is refused by `embrHalSleepCheck()`.
- **No callbacks before and after.** What the HAL knows, it restores. What only the
  program knows (a sensor's supply), it does around the call.
- **One call for one sleep.** A policy that sleeps again and again belongs to the
  [OS bridge](#under-an-os) or the program's loop.

Statuses: `INVALID` (nothing would wake it, or a pin can't), `UNSUPPORTED` (level not on
this chip), `BUSY` (a [veto](#who-may-veto-a-sleep) allows no sleep at all), `OK`.

## Who may veto a sleep

A DMA transfer dies when its clock stops. The program can't be expected to know that a
driver has one running.

```c
/* Counted. From a task or an interrupt. */
void embrHalSleepAllowAtMost(embrHalSleepLevel_t level); /* one more reason */
void embrHalSleepRelease(embrHalSleepLevel_t level);     /* one reason less */
```

- **The transfer engine does it for everybody.** SPI, ADC and UART sending all start and
  end in `src/hal/irq/async_op.c`: one reason in `Start`, given back when the callback has
  run or the cancel is over. I2C and CAN have their own state machines and get the same
  two calls. This is the pay-off of having written that code once.
- **Held for longer:** UART receiving into a ring (unless the UART is a wake source), a
  running PWM unless its duty is 0, a DAC waveform, an enabled quadrature timer, a USB
  device (also a suspended one, until its wake-up line is armed), a running `embrHalTimer_t` (see below).
- The counters change under the chip's lock. `embrHalSleep()` reads them with interrupts
  off, in the same step that commits to sleeping. So an interrupt that starts a transfer
  either comes first, and vetoes, or is pending, and wakes the chip.
- `embrHalSleepWhatHolds()` names who holds a reason, in debug builds. "Why doesn't it
  sleep?" is the question everybody asks about low power.
- Without the `power` module the two calls are empty inline functions.

**Timers.** `embrHalTimer_t` runs on a clock that stops at `CLOCKS`. Its list is shared
code (`timer_queue.c`), so the next due time is known: `embrHalSleep()` shortens
`wakeAfterMs` to it, and moves the clock forward after waking. A timer thus fires late by
the wake-up latency at most, and needs no veto unless it is due sooner than the level's
least useful time.

## Falling asleep and waking

The order is shared code (`src/hal/irq/power.c`). A backend fills in the steps marked •.

1. Check the config. Refuse before touching anything.
2. Interrupts off. Read the vetoes; choose the level.
3. • Arm the pins and the slow timer. If a pin has its level already, undo and return.
4. • Stop the tick. Note the slow clock's time.
5. Feed the watchdog.
6. • Wait until the debug UART has sent its last bit, if one is named.
7. • Sleep. A pending interrupt makes this return at once.
8. • Bring back the clocks that `embrHalSystemClockInit()` set. It keeps its config for
   this.
9. • Read and clear what woke it.
10. Move the tick and the microsecond clock forward by the slow clock's difference.
11. Interrupts on: what is pending runs now, with the clocks right.

Steps 7 to 10 run with interrupts off, because a handler that ran on the wrong clock
would send garbage or wait for the wrong time.

Time never goes back. The slow clock is coarser than the fast one, so step 10 rounds
down and carries the rest to the next sleep; many short sleeps don't add up to a drift.

## Waking by reset

`OFF` ends in a reset. Three things have to work together.

**Retained memory.** A small block with a checksum, at least 80 bytes minus its header:

```c
size_t embrHalRetainedSize(void);
bool   embrHalRetainedSave(const void *pData, size_t bytes);
bool   embrHalRetainedLoad(void *pData, size_t bytes); /* false after a power loss */
```

Backed by backup registers (STM32), POWMAN scratch or a kept SRAM bank (RP2350), and LP
or RTC memory (ESP32). The G474's SRAM2 and the others' larger areas come with
`pBackend` and a linker section, `EMBR_HAL_RETAINED`.

**The reset cause.** `embrHalSystemResetCause()` gets `EMBR_HAL_RESET_WAKE`, and
`embrHalSleepLastWake()` gives the result that `embrHalSleep()` couldn't return.

**Embr Boot.** Every wake-up runs the bootloader. It must

- not count it against the app: a new image has three trial starts before it is given up
  (`EMBR_BOOT_SLOT_TRIALS`), and crash-loop detection watches resets. An app that sleeps
  before it has confirmed itself would use up its trials by napping;
- find its mailbox: on the F411 it lies in RAM that `OFF` loses. An update request must
  be refused or carried in a backup register;
- start the app fast, if the product wants that. It checks a CRC over the whole image at
  each start, on the slow reset clock (the signature is only checked at the upload).

**The check is a build option,** `EMBR_BOOT_WAKE_CHECK`:

| Value | After waking from `OFF` | After any other reset |
| :-- | :-- | :-- |
| `full` (default) | the header and the whole body, as today | the same |
| `header` | the header, and the body only if the mark below is missing or doesn't match | the header and the whole body |

With `header`, the bootloader leaves a mark in retained memory once a body has passed: the
image's version and body hash, and a checksum over both. It counts only if the reset cause
says "woke from sleep" and it matches the header in flash. Each erase, each update and
each failed check deletes it first. What it can't see is flash that changes *during* a
sleep; that is found at the next power-on.

This relaxes the boot design's I-2, "whose header and body pass their checks at that
boot". So the design document gets the exception in writing, the information block says
which value a bootloader was built with, and both values run the whole boot suite,
power cuts included. A bootloader is never updated in the field, so a product decides this
once.

## The watchdog

| Chip | While asleep |
| :-- | :-- |
| STM32F411 | goes on in STOP and STANDBY; only a reset stops it (RM0383 p. 80, 82) |
| STM32G474 | the option bytes `IWDG_STOP` and `IWDG_STDBY` decide (RM0440 p. 112) |
| RP2350 | stands still in DORMANT, where every clock and so its tick stops (p. 447, 1107) |
| ESP32 | pauses, if set so: ESP-IDF's `wdt_hal_init()` does, and Embr's `watchdog.c`, which doesn't call that, has to. In light sleep ESP-IDF turns it on as a safety net if the program hasn't |

Embr Boot starts the watchdog, so on the F411 no sleep may be longer than its time. The
shared code splits a longer `wakeAfterMs`: wake, feed, sleep again, without returning to
the program. At `OFF` that isn't possible, so `embrHalSleepCheck()` refuses a time beyond
the watchdog's and says so in its documentation.

## Under an OS

A task doesn't call `embrHalSleep()`. The idle task does, when no task is ready.

```c
/* embr::os_hal */
typedef struct embrOsHalPowerPolicy
{
    embrHalSleepLevel_t     deepest;   /* CORE or CLOCKS; OFF is the program's decision */
    uint32_t                minIdleMs; /* don't bother for less */
    const embrHalWakePin_t *pPins;
    uint8_t                 pinCount;
} embrOsHalPowerPolicy_t;

bool embrOsHalPowerStart(const embrOsHalPowerPolicy_t *pPolicy);
```

- **FreeRTOS:** `configUSE_TICKLESS_IDLE` 2 and `portSUPPRESS_TICKS_AND_SLEEP()` from
  `embr::os_hal`: `eTaskConfirmSleepModeStatus()`, then `embrHalSleep()` with the time to
  the next task, then `vTaskStepTick()`. The kernel's tick counts whole ticks; the rest is
  carried, as in step 10.
- **RP2350, RISC-V:** Embr replaces the port's tick (`rp2350_riscv_tick.c`), so the
  suppression goes there.
- **ESP-IDF:** its own tickless idle and `esp_pm` do the work (`CONFIG_PM_ENABLE`,
  `CONFIG_FREERTOS_USE_TICKLESS_IDLE`). Vetoes become `esp_pm` locks. Embr configures and
  doesn't compete.
- **`CORE` is the first step and useful alone:** a WFI in the idle task, today missing on
  FreeRTOS. It needs none of the rest.

## Each backend

**STM32 (shared, with a table per family).** `HAL_PWR_EnterSTOPMode()` on the F4,
`HAL_PWREx_EnterSTOP0Mode()` and `...STOP1Mode()` on the G4; EXTI lines for pins through
the code that `gpio_irq` has; the RTC's wake-up timer for time. The RTC needs a clock:
LSI by default, LSE named in `pBackend`. Pins share lines by number, so two wake pins
with one number are refused.

**RP2350.** `xosc_dormant()` or its ROSC twin for `CLOCKS`, woken by
`gpio_set_dormant_irq_enabled()` or the POWMAN timer on LPOSC (p. 447). It wakes by the alarm
*happening*: one that has already gone off doesn't, so the alarm is set last and checked.
`powman_set_power_state()` for `OFF`, with `powman_enable_gpio_wakeup()` (4 pins) and
`powman_enable_alarm_wakeup_at_ms()`. The second core must be parked first. A debugger
keeps the power on unless `powman_set_debug_power_request_ignored()` says otherwise.

**ESP32.** `esp_light_sleep_start()` and `esp_deep_sleep_start()`. Pins by
`esp_sleep_enable_gpio_wakeup()` in light sleep, by EXT1 or
`esp_deep_sleep_enable_gpio_wakeup()` in deep sleep. ESP-IDF stops the other core and
restores what it owns. Embr drives UART, SPI and ADC below ESP-IDF's drivers, so what it
set in their registers has to be checked after each kind of sleep, and set again where a
power domain was off.

**Host.** A fake whose time the test moves, as for the watchdog and the timers.

## Twins

A twin has to fail when the firmware is wrong. For sleep that means modelling what stops.

- **Stopped clocks.** A sleeping chip's tick, timers, DMA, UART and SPI stand still. On
  the STM32s Renode's own timers can't be frozen, so a watcher logs an error for each
  interrupt that isn't a wake source. A byte that reaches a UART without a clock is lost.
- **After STOP** the chip runs on HSI. The model sets RCC back to that and logs an error
  for each use of a peripheral until the firmware has brought its clock back.
- **New models:** PWR and an RTC with its wake-up timer for both STM32s; DORMANT in XOSC
  and ROSC, and the POWMAN timer, power states and wake-ups; the P4's PMU and the S3's
  RTC_CNTL sleep requests, woken by timer and pins, enough for ESP-IDF's own code to run.
- **`OFF`** scrambles all RAM that isn't retained, then resets with the right cause. RAM
  that merely happens to survive is the classic bug that only shows on a real board.
- **`EmbrPowerProbe.cs`** logs each change of level with its time. From that come time
  per level, latency and the share of a duty cycle, never a current.

## Tests

| What | Where | Proof |
| :-- | :-- | :-- |
| Choice of level: vetoes, latency, wake sources, watchdog splitting | host | table-driven, each chip's limits |
| Vetoes against sleep, with a thread as the other core and the interrupt | host, ThreadSanitizer | no sleep while a transfer runs; no reason lost or left |
| The tick and the clock after a thousand random sleeps | host | never back, drift below one slow tick |
| A twin whose slow clock runs at 17, 32 and 47 kHz | F411 twin | the same sleep, within 1 % |
| A wake pin at every instruction on the way to sleep | six twins | never missed, as in `examples/sleep` |
| SPI, ADC, UART, I2C transfers running when the program wants to sleep | six twins | complete and correct, then it sleeps |
| Clocks after waking | six twins | the UART's baud rate is right in the first byte |
| `OFF`: cause, retained block, scrambled RAM | six twins | the program comes back and knows why |
| Ten thousand wake-ups with Embr Boot, also of an app that isn't confirmed | six twins, both checks | never enters update mode, uses no trial |
| `EMBR_BOOT_WAKE_CHECK=header`: a mark that is stale, damaged, or of another image | host and fuzzer | the whole body is checked |
| FreeRTOS: two tasks with odd periods, asleep between | six twins | same number of runs as awake; under 1 % awake |

Each concurrency test is checked by planting its bug. Planned plants: read the vetoes
before turning interrupts off; arm the timer after reading the clock; turn interrupts on
before the clocks are back; forget one release after a cancel; round time up.

Examples: `sleep_clocks` (time and pin), `sleep_off` (counts its wake-ups in retained
memory), `os_idle` (FreeRTOS).

**Not measured.** Current, wake-up latency on silicon and the drift of real RC clocks are
not tested. `docs/topics/low_power.md` says that, gives the vendors' figures only as links
to their datasheets, and lists what somebody with a board and a meter would do, so that
results can be contributed. `embrHalSleepGetLimits()` returns the datasheets' worst case,
with the page in a comment.

## Stages

| # | Stage | Done when |
| :-- | :-- | :-- |
| 0 | Confirm the facts in the manuals, with page numbers | done |
| 1 | WFI in FreeRTOS's idle task | done: `examples/os_idle`, and VMX Deck 0.7.4 turns it on |
| 2 | `power.h`, the shared order, vetoes in the transfer engine, the host fake | done |
| 3 | `CLOCKS` on the STM32F411, with PWR, RTC and RCC in the twin | done, in the twin |
| 4 | `CLOCKS` on the STM32G474 and RP2350 | done, in the twins |
| 5 | `CLOCKS` on the ESP32s | done, in the twins, under ESP-IDF's own sleep code |
| 6 | Tickless idle through `embr::os_hal`, and `esp_pm` | done: `embrOsHalPowerStart()`, `examples/os_sleep` on six twins. The clocks stand still 80 to 95 % of the time |
| 7 | `OFF`, retained memory, the reset cause | done, on six twins that fill the RAM with noise: `examples/sleep_off`, and `sleep_off_sweep` for a pin at any instruction on the way |
| 8 | Embr Boot across `OFF`, `EMBR_BOOT_WAKE_CHECK` | done: 10,000 wake-ups on the simulated device and the power-cut tests with both values, 100 (6 on the ESP32s) on the twins |
| 9 | UART as a wake source, where the chip can | done on every chip, by the RX pin: the first byte only wakes, the message after it arrives whole (`examples/sleep_uart`) |
| 10 | Documentation, release | done: Embr 4.0.0 |

Stages 1, 2 and 3 are useful without the others. 4 and 5 can run side by side. 7 needs 2
only. Each stage is a pull request or more and leaves `main` passing.

## Risks

| Risk | Answer |
| :-- | :-- |
| The twins agree with a wrong reading of the manual, and no board is there to tell | The biggest risk here. Stage 0 with page numbers; model and driver are checked against the manual separately, and against the vendor's own example for each mode; vendor functions rather than registers wherever they exist |
| It works and saves nothing: a pin floats, a regulator stays on | Can't be found without a meter. The documentation doesn't promise a saving |
| `header` hides damaged flash until the next power loss | Off by default, described where the option is, and shown in the information block |
| A chip can't be debugged while asleep, or becomes hard to flash | A build option keeps the debug port alive (STM32's DBGMCU, POWMAN's debug request). Examples stay awake for 2 s after a reset, so a flasher can connect |
| ESP-IDF changes its sleep code between versions | Only its public calls; Embr's registers are checked after waking, not assumed |
| Vetoes that are never released: the chip never sleeps, silently | `embrHalSleepWhatHolds()`, and each example fails if it doesn't reach its level |
| Backup registers are shared with other code | The block has a checksum and a fixed place that `pBackend` can move |
| Time drifts on RC clocks | Measured against the crystal, see above; what remains is reported by `embrHalSleepGetLimits()` |
