#!/usr/bin/env python3
"""Deterministic fresh search on development and selection data only."""

from __future__ import annotations

import argparse
import json
import random
from concurrent.futures import ProcessPoolExecutor
from contextlib import contextmanager, nullcontext
from dataclasses import asdict, dataclass
from itertools import repeat

from common import OUTPUT_ROOT, Sample, load_new_samples, load_run7_samples, split_samples
from detectors import Median3, V2Detector, V2Params, V3Detector, V3Params
from metrics import Metrics, Timeline, evaluate_prepared, prepare_timeline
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


@dataclass(frozen=True)
class Prepared:
    readings: list[tuple[Sample, int]]
    timeline: Timeline


def prepare(data: dict[str, list[Sample]]) -> dict[str, Prepared]:
    datasets = {}
    for name, samples in data.items():
        median = Median3()
        readings = [(sample, median.step(sample.reading)) for sample in samples]
        datasets[name] = Prepared(readings, prepare_timeline(samples))
    return datasets


def score(detector_type, params, prepared: dict[str, Prepared]) -> dict[str, Metrics]:
    results = {}
    for name, dataset in prepared.items():
        step = detector_type(params).step_filtered
        outputs = [step(sample, filtered) for sample, filtered in dataset.readings]
        results[name] = evaluate_prepared(dataset.timeline, outputs)
    return results


def evaluate_params(detector_type, params, data) -> tuple[tuple[int, ...], dict[str, Metrics]]:
    results = score(detector_type, params, prepare(data))
    return combined_rank(list(results.values())), results


def init_worker(prepared):
    # Each worker receives the dataset once, even across v2 and v3.
    global worker_data
    worker_data = prepared


def score_worker(detector_type, params):
    return params, score(detector_type, params, worker_data)


@contextmanager
def search_session(data, jobs: int):
    if jobs < 1:
        raise ValueError("jobs must be positive")
    prepared = prepare(data)
    workers = (ProcessPoolExecutor(jobs, initializer=init_worker, initargs=(prepared,))
               if jobs > 1 else nullcontext())
    with workers as pool:
        def search(detector_type, candidates, keep=20):
            if pool is None:
                results = ((p, score(detector_type, p, prepared)) for p in candidates)
            else:
                # Map preserves random draw order, including ties at the cutoff.
                results = pool.map(score_worker, repeat(detector_type), candidates, chunksize=8)
            return rank_trials(detector_type, results, keep)

        yield search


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


def run_search(detector_type, candidates, data, keep: int = 20, *, jobs: int = 1):
    with search_session(data, jobs) as search:
        return search(detector_type, candidates, keep)


def rank_trials(detector_type, trials, keep):
    strict = []
    balanced = []
    for index, (params, results) in enumerate(trials, 1):
        rank = combined_rank(list(results.values()))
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


def development_search(data, jobs: int):
    randomizer = random.Random(20260806)
    with search_session(data, jobs) as search:
        v2 = search(V2Detector, candidates_v2(randomizer, 1200), keep=30)
        base_pool = []
        for category in v2.values():
            base_pool.extend(item[1] for item in category[:15])
        v3 = search(V3Detector, candidates_v3(randomizer, base_pool, 1000), keep=30)
    return {
        "v2": {name: serialize(value) for name, value in v2.items()},
        "v3": {name: serialize(value) for name, value in v3.items()},
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=1, help="candidate workers (default 1)")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    output = development_search(datasets(), args.jobs)
    path = OUTPUT_ROOT / "development-search.json"
    path.write_text(json.dumps(output, indent=2) + "\n", encoding="utf-8")
    print(path)


if __name__ == "__main__":
    main()
