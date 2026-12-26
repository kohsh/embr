"""Fault-injection wiring and outside checks for the `rng` example."""

from __future__ import annotations

from typing import Optional

from embr.renode.examples import Result, Twin


def commands(board: str, twin: Twin) -> list[str]:
    """Arm one hardware health fault partway through `examples/rng/main.c`."""
    del twin
    if board == "stm32g474ce_weact":
        # 8 (bufA) + 8 (bufB) + 4 (odd) + 4 (chunk 0) = 24 words -> fault on chunk 1.
        return ["sysbus.rng InjectSeedErrorAfter 24"]
    if board in ("rp2350_pico2_arm", "rp2350_pico2_riscv"):
        # bufA (2 blocks) + bufB (2 blocks) + odd (1 block) + chunk 0 (1 block) = 6 blocks.
        return ["sysbus.trng InjectErrorAfter 6"]
    if board == "esp32p4_pico":
        # Bootloader enables SAR ADC once (write 1); app rng init is write 2, recovery is write 3.
        hook = (
            "if offset == 0x6004 and (value & (1 << 24)) != 0:\n"
            "    bus = self.GetMachine().SystemBus\n"
            "    c = getattr(self, '_rng_arm_cnt', 0) + 1\n"
            "    self._rng_arm_cnt = c\n"
            "    if c == 2:\n"
            "        self.GetMachine()['sysbus.lpaon'].InjectRandomStuck(0x1A4, 24, 4)\n"
            "    elif c >= 3:\n"
            "        self.GetMachine()['sysbus.lpaon'].ClearRandomStuck(0x1A4)\n"
        )
        return [f'sysbus SetHookAfterPeripheralWrite sysbus.peri1c """{hook}"""']
    if board == "esp32s3_feather":
        hook = (
            "if offset == 0x4 and (value & (1 << 24)) != 0:\n"
            "    c = getattr(self, '_rng_arm_cnt', 0) + 1\n"
            "    self._rng_arm_cnt = c\n"
            "    if c == 2:\n"
            "        self.GetMachine()['sysbus.peri4c'].InjectRandomStuck(0x907C, 24, 4)\n"
            "    elif c >= 3:\n"
            "        self.GetMachine()['sysbus.peri4c'].ClearRandomStuck(0x907C)\n"
        )
        return [f'sysbus SetHookAfterPeripheralWrite sysbus.peri5b """{hook}"""']
    return []


def check(result: Result, twin: Twin) -> Optional[str]:
    """Verify the injected RNG health error was both reported and recovered."""
    del twin
    if "rng health error reported" not in result.console:
        return "injected RNG health error was not reported"
    if "rng recovered" not in result.console:
        return "RNG did not recover after injected health error"
    recovered_markers = (
        "rng: seed error recovered",
        "trng: health error recovered",
        "rng: stuck fault recovered",
    )
    if not any(m in result.log for m in recovered_markers):
        return "RNG twin did not observe hardware recovery sequence"
    return None
