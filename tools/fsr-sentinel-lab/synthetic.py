"""Deterministic synthetic pressure, drift, shock, and scan-gap traces."""

from __future__ import annotations

import random

from common import Sample


def generate(seed: int, rows: int = 700) -> list[Sample]:
    randomizer = random.Random(seed)
    baseline = randomizer.randint(2400, 3300)
    pressure = 0
    target_pressure = 0
    truth = False
    next_transition = randomizer.randint(20, 70)
    t_ms = (0xFFFFFF00 if seed % 11 == 0 else 1000) & 0xFFFFFFFF
    samples: list[Sample] = []
    shock = 0

    for sequence in range(rows):
        if sequence == next_transition:
            truth = not truth
            if truth:
                target_pressure = randomizer.randint(90, 700)
                next_transition += randomizer.randint(5, 160)
            else:
                target_pressure = 0
                next_transition += randomizer.randint(5, 100)

        baseline += randomizer.choice((-2, -1, 0, 0, 0, 1, 2))
        if sequence % 173 == 0 and sequence:
            baseline += randomizer.randint(-180, 180)

        if pressure < target_pressure:
            pressure += min(target_pressure - pressure, randomizer.randint(35, 180))
        elif pressure > target_pressure:
            pressure -= min(pressure - target_pressure, randomizer.randint(25, 220))
        if truth and randomizer.random() < .08:
            pressure = max(20, min(900, pressure + randomizer.randint(-120, 120)))

        if not truth and shock == 0 and randomizer.random() < .012:
            shock = randomizer.choice((-1, 1)) * randomizer.randint(100, 500)
        shock = shock * 2 // 3
        noise = randomizer.randint(-18, 18)
        reading = max(0, min(4095, baseline + pressure + shock + noise))
        motion = 0
        if truth and randomizer.random() < .62:
            motion = randomizer.randint(1, 20)
        elif not truth and randomizer.random() < .08:
            motion = randomizer.randint(1, 10)

        dt_ms = 20
        if sequence and sequence % 211 == 0:
            dt_ms = randomizer.choice((80, 140, 240))
        t_ms = (t_ms + dt_ms) & 0xFFFFFFFF
        samples.append(
            Sample(
                sequence=sequence,
                scan=sequence,
                t_ms=t_ms,
                reading=reading,
                motion_x=motion,
                motion_y=0,
                truth=truth,
                truth_strict=truth,
                source=f"synthetic-{seed}",
            )
        )
    return samples


def development() -> list[Sample]:
    return [sample for seed in range(20) for sample in generate(seed)]


def locked() -> list[Sample]:
    return [sample for seed in range(20, 40) for sample in generate(seed)]
