#!/usr/bin/env python3
"""Deterministic fresh search on development and selection data only."""

from __future__ import annotations

import json
import random
from dataclasses import asdict

from common import OUTPUT_ROOT, load_new_samples, load_run7_samples, split_samples
from detectors import V2Detector, V2Params, V3Detector, V3Params, replay
from metrics import Metrics, evaluate
from synthetic import development as synthetic_development


def combined_rank(metrics: list[Metrics]) -> tuple[int, ...]:
    return (
        sum(item.false_on_runs_over_250_ms for item in metrics),
        max(item.max_false_on_ms for item in metrics),
        sum(item.false_off_runs_over_100_ms for item in metrics),
        max(item.max_false_off_ms for item in metrics),
        sum(item.false_on_ms + item.false_off_ms for item in metrics),
        sum(abs(item.output_transitions - item.truth_transitions) for item in metrics),
    )


def balanced_rank(metrics: list[Metrics]) -> tuple[int, ...]:
    false_on = sum(item.false_on_runs_over_250_ms for item in metrics)
    false_off = sum(item.false_off_runs_over_100_ms for item in metrics)
    return (
        false_on * 4 + false_off,
        false_on,
        false_off,
        sum(item.false_on_ms * 2 + item.false_off_ms for item in metrics),
        max(item.max_false_on_ms for item in metrics),
        max(item.max_false_off_ms for item in metrics),
    )


def datasets() -> dict[str, list]:
    new = split_samples(load_new_samples())
    run7 = split_samples(load_run7_samples())
    return {
        "gp28_development": new["development"],
        "run7_development": run7["development"],
        "synthetic_development": synthetic_development(),
    }


def evaluate_params(detector_type, params, data) -> tuple[tuple[int, ...], dict[str, Metrics]]:
    results = {
        name: evaluate(samples, replay(detector_type(params), samples))
        for name, samples in data.items()
    }
    return combined_rank(list(results.values())), results


def candidates_v2(randomizer: random.Random, count: int):
    choices = {
        "center_rate": (8, 12, 20, 30, 45, 70),
        "touch_delta": (50, 70, 90, 110, 140, 180, 240),
        "touch_confirm_ms": (20, 40, 60, 80),
        "peak_decay": (0, 5, 10, 15, 25, 40),
        "release_drop": (40, 60, 80, 100, 130, 170, 220),
        "release_floor_margin": (-30, 0, 30, 60, 90),
        "release_confirm_ms": (20, 40, 60, 80, 120),
        "recovery_blank_ms": (20, 40, 60, 100),
        "gap_release_ms": (80, 120, 200),
    }
    seen = set()
    while len(seen) < count:
        values = tuple(randomizer.choice(value) for value in choices.values())
        if values in seen:
            continue
        seen.add(values)
        yield V2Params(**dict(zip(choices, values)))


def candidates_v3(randomizer: random.Random, finalists: list[V2Params], count: int):
    choices = {
        "motion_threshold": (1, 3, 6, 12),
        "motion_touch_delta": (30, 50, 70, 90, 120),
        "motion_hold_ms": (20, 40, 80, 120),
        "motion_release_extra_ms": (0, 20, 40, 80, 120),
    }
    seen = set()
    while len(seen) < count:
        base = randomizer.choice(finalists)
        extras = tuple(randomizer.choice(value) for value in choices.values())
        values = tuple(asdict(base).values()) + extras
        if values in seen:
            continue
        seen.add(values)
        yield V3Params(**asdict(base), **dict(zip(choices, extras)))


def run_search(detector_type, candidates, data, keep: int = 20):
    strict = []
    balanced = []
    for index, params in enumerate(candidates, 1):
        rank, results = evaluate_params(detector_type, params, data)
        strict.append((rank, params, results))
        strict.sort(key=lambda item: item[0])
        del strict[keep:]
        balanced.append((balanced_rank(list(results.values())), params, results))
        balanced.sort(key=lambda item: item[0])
        del balanced[keep:]
        if index % 100 == 0:
            print(detector_type.__name__, index, "strict", strict[0][0], strict[0][1])
            print(detector_type.__name__, index, "balanced", balanced[0][0], balanced[0][1])
    return {"strict": strict, "balanced": balanced}


def serialize(leaders):
    return [
        {
            "rank": list(rank),
            "params": asdict(params),
            "metrics": {name: value.to_dict() for name, value in results.items()},
        }
        for rank, params, results in leaders
    ]


def main() -> None:
    data = datasets()
    randomizer = random.Random(20260806)
    v2 = run_search(V2Detector, candidates_v2(randomizer, 1200), data, keep=30)
    base_pool = []
    for category in v2.values():
        base_pool.extend(item[1] for item in category[:15])
    v3 = run_search(
        V3Detector,
        candidates_v3(randomizer, base_pool, 1000),
        data,
        keep=30,
    )
    output = {
        "v2": {name: serialize(value) for name, value in v2.items()},
        "v3": {name: serialize(value) for name, value in v3.items()},
    }
    path = OUTPUT_ROOT / "development-search.json"
    path.write_text(json.dumps(output, indent=2) + "\n", encoding="utf-8")
    print(path)


if __name__ == "__main__":
    main()
