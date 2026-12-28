"""How long the `sleep_off` example really was off, and who turned the chip on again."""

from __future__ import annotations

import re
from typing import Optional

from embr.renode.examples import Result, Twin

#: The slow clock: as slow, as usual and as fast as the datasheet allows.
VARIANTS = ("slow", "usual", "fast")
STM32_RATES = {"slow": 17000, "usual": 32000, "fast": 47000}
RP2350_RATES = {"slow": 26215, "usual": 32768, "fast": 39321}
ESP32_RATES = {"slow": 100000, "usual": 136000, "fast": 180000}
#: The pin comes this many ms after the chip is off: too late for all but the long sleep.
PRESS_MS = 700.0
#: Off for so long, in ms: so many times by the time, once by the pin, once with a watchdog.
TIMES = {"esp32p4_pico": 3, "esp32s3_feather": 3}
#: An ESP32's start takes a slow computer ten seconds.
TIMEOUT_S = 300.0
#: What the sleep's time has begun with before the chip is off: the slow clock is measured.
BEFORE_MS = 25.0
#: The Black Pill's key holds PA0 high until it is pressed, here and after each reset.
NO_KEY = ("sysbus.gpioPortA Unregister sysbus.gpioPortA.key", "sysbus.gpioPortA OnGPIO 0 false")


def variant(board: str, name: str) -> list[str]:
    """Monitor commands for this rate."""
    press = f"{PRESS_MS * 1000:.0f}"
    if board.startswith("rp2350"):
        return [f"sysbus.powman LposcHz {RP2350_RATES[name]}", f"sysbus.powman PressUs {press}", "sysbus.gpio OnGPIO 5 false"]
    if board.startswith("esp32"):
        domain, pin = ("lpaon", 4) if "p4" in board else ("rtccntl", 10)
        rate = ESP32_RATES[name]
        return [f"sysbus.{domain} SlowHz {rate}", f"sysbus.timg0 SlowHz {rate}", f"sysbus.timg1 SlowHz {rate}",
                f"sysbus.{domain} PressUs {press}", f"sysbus.gpio OnGPIO {pin} false"]
    return [f"sysbus.slow_clock LsiHz {STM32_RATES[name]}", f"sysbus.power PressUs {press}",
            *(NO_KEY if "f411" in board else [])]


def check(result: Result, _twin: Twin) -> Optional[str]:
    """Real time, by the emulator's clock."""
    board = next((name for name in TIMES if name.split("_")[0] in result.log), "")
    meant_ms = (250.0,) * TIMES.get(board, 10) + (PRESS_MS, 250.0)
    wrong = re.search(r"WRONG, .*", result.log)
    if wrong:
        return wrong.group(0)
    # The RP2350's goes off with the chip.
    if "stm32" in result.log and "the watchdog wouldn't let it sleep longer" not in result.console:
        return "it would have slept through the watchdog"
    times = {what: [int(at) / 1000 for at in re.findall(rf"(?:power|sequencer|lpaon|rtccntl): {what} at (\d+) us", result.log)]
             for what in ("off", "on")}
    slept = [on - off for off, on in zip(times["off"], times["on"])]
    print("       off for " + ", ".join(f"{ms:.1f}" for ms in slept) + " ms")
    if len(slept) != len(meant_ms) or len(times["off"]) != len(meant_ms):
        return f"off {len(times['off'])} times, not {len(meant_ms)}"
    for ms, meant in zip(slept, meant_ms):
        before = 0 if meant == PRESS_MS else BEFORE_MS
        if not meant * 0.98 - before <= ms <= meant * 1.02 + 1:
            return f"{ms:.1f} ms, not {meant:.0f}"
    return None
