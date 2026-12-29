"""How long the `sleep_clocks` example really slept, and whether its clocks came back."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import LED, SWEEP_MODEL, Result, Twin, edges, sweep_parts

INCLUDES = (SWEEP_MODEL,)
#: The slow clock: as slow, as usual and as fast as the datasheet allows. And a chip that is
#: back late each time, by more than the HAL allows for, when its timers were due already.
VARIANTS = ("slow", "usual", "fast", "late")
#: Its rates in Hz.
STM32_RATES = {"slow": 17000, "fast": 47000, "usual": 32000}
ESP32_RATES = {"slow": 100000, "fast": 180000, "usual": 136000}
RP2350_RATES = {"slow": 26215, "fast": 39321, "usual": 32768}
#: How many instructions later the pin rises each round. In steps of 1 it comes everywhere on
#: the way down, but the last 50 rounds are over before the clocks have stopped. The RP2350
#: first waits up to 200000 for its slow clock.
STM32_STEPS = {"slow": 997, "usual": 1, "fast": 1499, "late": 1}
ESP32_STEPS = {"slow": 9973, "usual": 10007, "fast": 7919, "late": 10007}
RP2350_STEPS = {"slow": 11987, "usual": 12007, "fast": 7919, "late": 12007}
#: Milliseconds with the LED on: one sleep, 25 periods of a timer, a sleep with a watchdog.
PHASES = (250.0, 1000.0, 3000.0)


def parts(board: str, _twin: Twin) -> str:
    """The sweep between the two pins."""
    return sweep_parts(board)


def variant(board: str, name: str) -> list[str]:
    """Monitor commands for this rate. On the STM32s the watchdog runs at it, too."""
    if board.startswith("rp2350"):
        rate = RP2350_RATES.get(name, RP2350_RATES["usual"])
        step = RP2350_STEPS[name]
        return [f"sysbus.sweep Step {step}", f"sysbus.powman LposcHz {rate}", f"sysbus.xosc LateUs {2000 if name == 'late' else 0}"]
    if board.startswith("esp32"):
        rate = ESP32_RATES.get(name, ESP32_RATES["usual"])
        domain = "lpaon" if "p4" in board else "rtccntl"
        return [f"sysbus.sweep Step {ESP32_STEPS[name]}", f"sysbus.{domain} SlowHz {rate}", f"sysbus.timg0 SlowHz {rate}",
                f"sysbus.timg1 SlowHz {rate}", f"sysbus.{domain} WakeUs {2000 if name == 'late' else 200}"]
    rate = STM32_RATES.get(name, STM32_RATES["usual"])
    watchdog = ("lsi_watchdog: Timers.STM32_IndependentWatchdog @ sysbus 0x40003000 "
                f"{{ frequency: {rate}; windowOption: false; defaultPrescaler: 0x4 }}")
    return [
        f"sysbus.sweep Step {STM32_STEPS[name]}",
        f"sysbus.slow_clock LsiHz {rate}",
        f"sysbus.slow_clock LateUs {8000 if name == 'late' else 0}",
        "sysbus Unregister sysbus.iwdg",
        f'machine LoadPlatformDescriptionFromString "{watchdog}"',
    ]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Real time, by the emulator's clock."""
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    seen = edges(result, LED)[-2 * len(PHASES):]
    if len(seen) != 2 * len(PHASES):
        return f"{len(seen)} changes of the LED"
    slept = [(off.at - on.at) / 1000 for on, off in zip(seen[::2], seen[1::2])]
    asleep = len(re.findall(r"stopped at \d+ us(?:(?!woke at|stopped at).)*?sweep: window \d+ round \d+: at",
                            result.log, re.DOTALL))
    if asleep < 10 and not (result.board.startswith("stm32") and STM32_STEPS[result.variant] == 1):
        return f"the pin rose only {asleep} times while the clocks stood still"
    stops = [int(at) for at in re.findall(r"(?:power|xosc|lpaon|rtccntl): stopped at (\d+) us", result.log)]
    wakes = [int(at) for at in re.findall(r"(?:power|xosc|lpaon|rtccntl): woke at (\d+) us", result.log)]
    stopped = sum(wake - stop for stop, wake in zip(stops, wakes)
                  if seen[-2].at <= stop < seen[-1].at) / (10 * PHASES[-1])
    print(f"       the pin rose {asleep} times in it; it slept " + ", ".join(f"{ms:.1f}" for ms in slept)
          + f" ms; the clocks stood still {stopped:.1f} % of the last")
    for ms, meant in zip(slept, PHASES):
        if not meant * 0.99 <= ms <= meant * 1.01 + 1:
            return f"{ms:.1f} ms, not {meant:.0f}"
    return None if stopped > 95 else "it hardly stopped the clocks"
