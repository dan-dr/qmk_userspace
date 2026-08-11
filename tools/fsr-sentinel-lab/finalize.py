#!/usr/bin/env python3
"""Select development finalists, freeze them, then run all replay partitions."""

from __future__ import annotations

import json
from dataclasses import asdict

from common import OUTPUT_ROOT, load_new_samples, load_run7_samples, split_samples
from detectors import V2Detector, V2Params, V3Detector, V3Params, replay
from metrics import evaluate
from search import balanced_rank, combined_rank
from synthetic import development as synthetic_development
from synthetic import locked as synthetic_locked


SEARCH_PATH = OUTPUT_ROOT / "development-search.json"
RESULTS_PATH = OUTPUT_ROOT / "locked-finalists.json"


def candidate_pool(data: dict, version: str, params_type):
    unique = {}
    for category in data[version].values():
        for candidate in category:
            params = params_type(**candidate["params"])
            unique[tuple(asdict(params).values())] = params
    return list(unique.values())


def selection_data() -> dict[str, list]:
    new = split_samples(load_new_samples())
    run7 = split_samples(load_run7_samples())
    return {
        "gp28_selection": new["selection"],
        "run7_selection": run7["selection"],
        "synthetic_development": synthetic_development(),
    }


def select(detector_type, candidates, ranker, require_coverage=False):
    leaders = []
    data = selection_data()
    for params in candidates:
        metrics = {
            name: evaluate(samples, replay(detector_type(params), samples))
            for name, samples in data.items()
        }
        if require_coverage and any(
            name != "synthetic_development"
            and value.output_transitions * 2 < value.truth_transitions
            for name, value in metrics.items()
        ):
            continue
        rank = ranker(list(metrics.values()))
        leaders.append((rank, params, metrics))
    leaders.sort(key=lambda item: item[0])
    return leaders[0]


def all_replays(detector_type, params):
    new = split_samples(load_new_samples())
    run7 = split_samples(load_run7_samples())
    data = {
        **{f"gp28_{name}": rows for name, rows in new.items()},
        **{f"run7_{name}": rows for name, rows in run7.items()},
        "synthetic_development": synthetic_development(),
        "synthetic_locked": synthetic_locked(),
    }
    return {
        name: evaluate(samples, replay(detector_type(params), samples)).to_dict()
        for name, samples in data.items()
    }


def main() -> None:
    search = json.loads(SEARCH_PATH.read_text(encoding="utf-8"))
    v2 = select(
        V2Detector,
        candidate_pool(search, "v2", V2Params),
        combined_rank,
        require_coverage=True,
    )
    v3 = select(
        V3Detector,
        candidate_pool(search, "v3", V3Params),
        balanced_rank,
    )
    result = {
        "selection_policy": {
            "v2": "coverage-gated stuck-safe lexicographic contract rank",
            "v3": "balanced perceptible-run rank with false-on weight 4",
        },
        "v2": {
            "selection_rank": list(v2[0]),
            "params": asdict(v2[1]),
            "selection_metrics": {name: value.to_dict() for name, value in v2[2].items()},
            "all_replays": all_replays(V2Detector, v2[1]),
        },
        "v3": {
            "selection_rank": list(v3[0]),
            "params": asdict(v3[1]),
            "selection_metrics": {name: value.to_dict() for name, value in v3[2].items()},
            "all_replays": all_replays(V3Detector, v3[1]),
        },
    }
    RESULTS_PATH.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
