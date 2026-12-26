"""Outside checks for the `dac` example: verifies immediate writes and the 1 kHz sine."""

from __future__ import annotations

import math
import re
from typing import Optional

from embr.renode.examples import Result, Twin

SINE_SAMPLES = 32
EXPECTED_SINE_12BIT = [
    int(round(32767.5 + 32767.5 * math.sin(2.0 * math.pi * i / SINE_SAMPLES))) >> 4
    for i in range(SINE_SAMPLES)
]


def check(result: Result, twin: Twin) -> Optional[str]:
    """Verify immediate full-scale writes, sine sample values, and 1 kHz period."""
    del twin
    found = re.findall(r"dac: ch 1 value (\d+) at (\d+) us", result.log)
    samples = [(int(val), int(at)) for val, at in found]
    if len(samples) < 3 + SINE_SAMPLES * 4:
        return f"too few DAC samples logged ({len(samples)})"

    # First three writes after Create()'s initial 0 are 0, 2048, 4095.
    vals = [v for v, _ in samples]
    if not any(vals[i : i + 3] == [0, 2048, 4095] for i in range(min(6, len(vals) - 2))):
        return f"immediate full-scale writes [0, 2048, 4095] not seen in {vals[:8]}"

    # Locate the start of the 1 kHz sine wave (matching 4 full consecutive cycles).
    start = None
    for idx in range(len(samples) - SINE_SAMPLES * 4):
        if all(
            abs(samples[idx + k][0] - EXPECTED_SINE_12BIT[k % SINE_SAMPLES]) <= 1
            for k in range(SINE_SAMPLES * 4)
        ):
            start = idx
            break
    if start is None:
        return f"4 consecutive 1 kHz sine cycles not found (first 40 values: {vals[:40]})"

    # Check cycle-to-cycle period (32 samples at 32 kHz = 1000 us).
    periods = [
        samples[start + (c + 1) * SINE_SAMPLES][1] - samples[start + c * SINE_SAMPLES][1]
        for c in range(3)
    ]
    bad = [p for p in periods if not 980 <= p <= 1020]
    if bad:
        return f"sine period out of 1 kHz bounds: {periods} us"
    return None
