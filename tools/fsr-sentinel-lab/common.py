"""Shared immutable-data loading and causal truth construction."""

from __future__ import annotations

import csv
import hashlib
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable


REPOSITORY = Path(__file__).resolve().parents[2]
NEW_ROOT = REPOSITORY / "fsr-recordings/2026-08-06-scan-161857"
NEW_SAMPLES = (
    NEW_ROOT / "analysis/sentinel-successors/input/samples.csv"
)
RUN7_TIMELINE = (
    REPOSITORY
    / "fsr-recordings/2026-08-03-video-run7/analysis/validation-output"
    / "canonical-timeline.csv"
)
OUTPUT_ROOT = NEW_ROOT / "analysis/sentinel-successors"

NEW_SAMPLES_SHA256 = (
    "07818e690b6e576020d91be80caf18e11a8d42915439b44e60a01bddadf16d8b"
)
RUN7_TIMELINE_SHA256 = (
    "92678c96afea2799136c77149433060516566a5f0376e0140a2794ad3330da59"
)


@dataclass(frozen=True)
class Sample:
    sequence: int
    scan: int
    t_ms: int
    reading: int
    motion_x: int
    motion_y: int
    truth: bool
    truth_strict: bool | None
    source: str


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require_hash(path: Path, expected: str) -> None:
    actual = sha256(path)
    if actual != expected:
        raise RuntimeError(f"unexpected SHA-256 for {path}: {actual}")


def load_new_samples() -> list[Sample]:
    require_hash(NEW_SAMPLES, NEW_SAMPLES_SHA256)
    with NEW_SAMPLES.open(newline="", encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))

    samples: list[Sample] = []
    touched = False
    high_count = 0
    low_count = 0
    for row in rows:
        p28 = int(row["p28"])
        if p28 >= 100:
            high_count += 1
            low_count = 0
        elif p28 <= 60:
            low_count += 1
            high_count = 0
        else:
            high_count = 0
            low_count = 0
        if not touched and high_count >= 3:
            touched = True
        elif touched and low_count >= 3:
            touched = False
        samples.append(
            Sample(
                sequence=int(row["sequence"]),
                scan=int(row["scan"]),
                t_ms=int(row["t_ms"]),
                reading=int(row["reading"]),
                motion_x=int(row["motion_x"]),
                motion_y=int(row["motion_y"]),
                truth=touched,
                truth_strict=touched,
                source="gp28",
            )
        )
    return samples


def load_run7_samples() -> list[Sample]:
    require_hash(RUN7_TIMELINE, RUN7_TIMELINE_SHA256)
    with RUN7_TIMELINE.open(newline="", encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    samples: list[Sample] = []
    for row in rows:
        strict_text = row["truth_strict"]
        strict = None
        if strict_text == "certain_contact":
            strict = True
        elif strict_text == "certain_no_contact":
            strict = False
        samples.append(
            Sample(
                sequence=int(row["sequence"]),
                scan=int(row["scan"]),
                t_ms=int(row["t_ms"]),
                reading=int(row["reading"]),
                motion_x=0,
                motion_y=0,
                truth=row["truth_nominal"] == "contact",
                truth_strict=strict,
                source="run7",
            )
        )
    return samples


def split_samples(samples: list[Sample]) -> dict[str, list[Sample]]:
    first = len(samples) * 60 // 100
    second = len(samples) * 80 // 100
    return {
        "development": samples[:first],
        "selection": samples[first:second],
        "locked": samples[second:],
    }


def quantile(values: Iterable[int], percentile: float) -> int:
    ordered = sorted(values)
    if not ordered:
        return 0
    index = round((len(ordered) - 1) * percentile)
    return ordered[index]


def truth_runs(samples: list[Sample]) -> list[tuple[bool, int, int]]:
    if not samples:
        return []
    runs: list[tuple[bool, int, int]] = []
    state = samples[0].truth
    start = 0
    for index, sample in enumerate(samples[1:], 1):
        if sample.truth != state:
            runs.append((state, start, index - 1))
            state = sample.truth
            start = index
    runs.append((state, start, len(samples) - 1))
    return runs
