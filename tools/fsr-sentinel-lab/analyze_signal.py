#!/usr/bin/env python3
"""Print signal facts used to bound fresh candidate structures."""

from __future__ import annotations

from common import load_new_samples, load_run7_samples, quantile, truth_runs


def describe(name: str, samples: list) -> None:
    false_values = [sample.reading for sample in samples if not sample.truth]
    true_values = [sample.reading for sample in samples if sample.truth]
    print(f"{name}: {len(samples)} samples, {len(truth_runs(samples))} truth runs")
    for label, values in (("no_contact", false_values), ("contact", true_values)):
        points = [quantile(values, value) for value in (0, .01, .1, .5, .9, .99, 1)]
        print(f"  {label:10s} n={len(values):5d} q={points}")

    onset_deltas = []
    release_deltas = []
    for state, start, _end in truth_runs(samples):
        if start < 5:
            continue
        before = quantile((s.reading for s in samples[start - 5:start]), .5)
        after = quantile((s.reading for s in samples[start:start + 5]), .5)
        (onset_deltas if state else release_deltas).append(after - before)
    for label, values in (("onset_delta", onset_deltas), ("release_delta", release_deltas)):
        points = [quantile(values, value) for value in (0, .1, .25, .5, .75, .9, 1)]
        print(f"  {label:13s} n={len(values):4d} q={points}")

    for state, label in ((True, "contact_ms"), (False, "no_contact_ms")):
        durations = [
            samples[end].t_ms - samples[start].t_ms + 20
            for value, start, end in truth_runs(samples)
            if value == state
        ]
        points = [quantile(durations, value) for value in (0, .1, .25, .5, .75, .9, .99, 1)]
        print(f"  {label:13s} n={len(durations):4d} q={points}")


def main() -> None:
    describe("2026-08-06 GP28 witness", load_new_samples())
    describe("Run7 nominal", load_run7_samples())


if __name__ == "__main__":
    main()
