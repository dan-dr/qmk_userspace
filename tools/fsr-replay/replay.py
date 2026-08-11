#!/usr/bin/env python3
"""Replay FSR recordings through the current and candidate detectors."""

from __future__ import annotations

import argparse
import csv
import json
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Iterable, Optional

from detectors import CurrentDetector, DetectorInput, DetectorOutput, ShockDetector


@dataclass(frozen=True)
class Scan:
    scan_index: int
    nominal_ms: int
    elapsed_ms: int
    video_ms: Optional[int]
    source_line: int
    reading: int
    threshold: int
    original_event: Optional[str]
    original_reference: Optional[int]
    original_trigger: Optional[int]
    original_touched: Optional[bool]
    manual_calibration: bool = False


@dataclass(frozen=True)
class ReplayRow:
    scan: Scan
    output: DetectorOutput


def _optional_int(value: Optional[str]) -> Optional[int]:
    return int(value) if value not in (None, "") else None


def _read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(newline="", encoding="utf-8") as handle:
        return list(csv.DictReader(handle))


def load_scans(session: Path) -> list[Scan]:
    samples_path = session / "samples.csv"
    if not samples_path.exists():
        raise FileNotFoundError(f"missing recording: {samples_path}")

    samples = _read_csv(samples_path)
    merged: list[dict[str, str]] = list(samples)
    calibration_requests: list[int] = []

    events_path = session / "events.csv"
    if events_path.exists():
        for event in _read_csv(events_path):
            if event["event"] == "calibration_requested":
                calibration_requests.append(int(event["source_line"]))
            if event.get("reading"):
                merged.append(event)

    merged.sort(key=lambda row: int(row["source_line"]))
    pending_requests = iter(sorted(calibration_requests))
    next_request = next(pending_requests, None)
    manual_pending = False
    scans: list[Scan] = []

    for row in merged:
        source_line = int(row["source_line"])
        while next_request is not None and next_request < source_line:
            manual_pending = True
            next_request = next(pending_requests, None)

        event = row.get("event") or None
        manual_calibration = event == "calibration_manual" or manual_pending
        if manual_calibration:
            manual_pending = False

        scans.append(
            Scan(
                scan_index=len(scans),
                nominal_ms=len(scans) * 20,
                elapsed_ms=int(row["elapsed_ms"]),
                video_ms=_optional_int(row.get("video_ms")),
                source_line=source_line,
                reading=int(row["reading"]),
                threshold=int(row["touch_threshold"]),
                original_event=event if event in ("touch", "release") else None,
                original_reference=_optional_int(row.get("reference")),
                original_trigger=_optional_int(row.get("trigger")),
                original_touched=(
                    bool(int(row["touched"])) if row.get("touched") not in (None, "") else None
                ),
                manual_calibration=manual_calibration,
            )
        )
    return scans


def replay(scans: Iterable[Scan], detector_name: str) -> list[ReplayRow]:
    detector = CurrentDetector() if detector_name == "current" else ShockDetector()
    return [
        ReplayRow(
            scan=scan,
            output=detector.step(
                DetectorInput(
                    reading=scan.reading,
                    threshold=scan.threshold,
                    manual_calibration=scan.manual_calibration,
                )
            ),
        )
        for scan in scans
    ]


def compare_current(rows: Iterable[ReplayRow]) -> dict[str, int]:
    counts = {
        "state_transition_mismatches": 0,
        "state_mismatches": 0,
        "diagnostic_reference_mismatches": 0,
        "diagnostic_trigger_mismatches": 0,
    }
    for row in rows:
        scan = row.scan
        output = row.output
        if output.event != scan.original_event:
            counts["state_transition_mismatches"] += 1
        if output.reference != scan.original_reference:
            counts["diagnostic_reference_mismatches"] += 1
        if output.trigger != scan.original_trigger:
            counts["diagnostic_trigger_mismatches"] += 1
        if output.touched != scan.original_touched:
            counts["state_mismatches"] += 1
    return counts


def original_state_comparison(rows: list[ReplayRow]) -> dict[str, object]:
    occupancy = {
        "both_idle": 0,
        "original_only_touched": 0,
        "candidate_only_touched": 0,
        "both_touched": 0,
    }
    for row in rows:
        key = {
            (False, False): "both_idle",
            (True, False): "original_only_touched",
            (False, True): "candidate_only_touched",
            (True, True): "both_touched",
        }[(bool(row.scan.original_touched), row.output.touched)]
        occupancy[key] += 1

    intervals: list[tuple[int, int]] = []
    start: Optional[int] = None
    for row in rows:
        if row.scan.original_event == "touch":
            start = row.scan.scan_index
        elif row.scan.original_event == "release" and start is not None:
            intervals.append((start, row.scan.scan_index))
            start = None
    if start is not None and rows:
        intervals.append((start, rows[-1].scan.scan_index))

    latencies: list[int] = []
    for start, end in intervals:
        candidate_touch = next(
            (
                row.scan.scan_index
                for row in rows[start : end + 1]
                if row.output.event == "touch"
            ),
            None,
        )
        if candidate_touch is not None:
            latencies.append((candidate_touch - start) * 20)

    return {
        "occupancy_scans": occupancy,
        "original_touch_intervals": len(intervals),
        "intervals_with_candidate_touch": len(latencies),
        "candidate_touch_latency_ms": latencies,
        "warning": "Original firmware state is diagnostic, not physical ground truth.",
    }


def load_labels(path: Optional[Path], session_name: str) -> list[dict[str, str]]:
    if path is None:
        return []
    return [row for row in _read_csv(path) if row["session"] == session_name]


def score_labels(rows: list[ReplayRow], labels: list[dict[str, str]]) -> dict[str, object]:
    scored: list[dict[str, object]] = []
    for label in labels:
        start = int(label["start_video_ms"])
        end = int(label["end_video_ms"])
        selected = [
            row
            for row in rows
            if row.scan.video_ms is not None and start <= row.scan.video_ms <= end
        ]
        touched_scans = sum(row.output.touched for row in selected)
        episodes = sum(row.output.event == "touch" for row in selected)
        scored.append(
            {
                "label": label["label"],
                "start_video_ms": start,
                "end_video_ms": end,
                "scans": len(selected),
                "touched_scans": touched_scans,
                "touched_ms": touched_scans * 20,
                "touch_episodes": episodes,
            }
        )
    return {"intervals": scored}


def summarize(
    rows: list[ReplayRow], detector_name: str, labels: list[dict[str, str]]
) -> dict[str, object]:
    events = [row for row in rows if row.output.event]
    states: dict[str, int] = {}
    reasons: dict[str, int] = {}
    for row in rows:
        states[row.output.state] = states.get(row.output.state, 0) + 1
        if row.output.reason:
            reasons[row.output.reason] = reasons.get(row.output.reason, 0) + 1
    summary: dict[str, object] = {
        "detector": detector_name,
        "scans": len(rows),
        "touches": sum(row.output.event == "touch" for row in events),
        "releases": sum(row.output.event == "release" for row in events),
        "final_state": rows[-1].output.state if rows else None,
        "state_scans": states,
        "transition_reasons": reasons,
        "labels": score_labels(rows, labels),
        "original_state_comparison": original_state_comparison(rows),
    }
    if detector_name == "current":
        summary["golden_comparison"] = compare_current(rows)
    return summary


def write_timeline(path: Path, rows: Iterable[ReplayRow]) -> None:
    fieldnames = [
        "scan_index",
        "nominal_ms",
        "elapsed_ms",
        "video_ms",
        "source_line",
        "reading",
        "original_event",
        "original_touched",
        "state",
        "touched",
        "event",
        "reason",
        "reference",
        "trigger",
        "recovery_anchor",
        "recovery_level",
        "touch_score",
    ]
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        for row in rows:
            values = {
                "scan_index": row.scan.scan_index,
                "nominal_ms": row.scan.nominal_ms,
                "elapsed_ms": row.scan.elapsed_ms,
                "video_ms": row.scan.video_ms,
                "source_line": row.scan.source_line,
                "reading": row.scan.reading,
                "original_event": row.scan.original_event,
                "original_touched": row.scan.original_touched,
                **asdict(row.output),
            }
            writer.writerow({name: values.get(name) for name in fieldnames})


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("session", type=Path)
    parser.add_argument("--detector", choices=("current", "shock"), default="shock")
    parser.add_argument("--labels", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    scans = load_scans(args.session)
    rows = replay(scans, args.detector)
    labels = load_labels(args.labels, args.session.name)
    if args.output:
        write_timeline(args.output, rows)
    print(json.dumps(summarize(rows, args.detector, labels), indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
