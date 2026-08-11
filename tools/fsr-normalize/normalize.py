#!/usr/bin/env python3
"""Normalize QMK FSR console logs into analysis samples.csv.

Accepts the historical rolling-reference lines, the mid-era edge-detector
lines, and the current Sentinel `FSR SCAN` lines. Missing fields are left
blank so downstream tools can ignore columns they do not understand.
"""

from __future__ import annotations

import argparse
import csv
import re
import sys
from dataclasses import asdict, dataclass, fields
from pathlib import Path
from typing import Iterable, Optional, TextIO


ANSI_ESCAPE = re.compile(r"\x1b(?:[@-Z\\-_]|\[[0-?]*[ -/]*[@-~])")

# Rolling-reference / run1–run7 captures (optional TOUCH|RELEASE prefix).
LEGACY_RE = re.compile(
    r"(?:host_ms:(?P<host_ms>\d+)\s+)?"
    r".*?FSR\s+(?:(?P<event>TOUCH|RELEASE)\s+)?"
    r"scan:(?P<scan>\d+)\s+"
    r"t_ms:(?P<t_ms>\d+)\s+"
    r"reading:(?P<reading>-?\d+)\s+"
    r"reference:(?P<reference>-?\d+)\s+"
    r"trigger:(?P<trigger>-?\d+)\s+"
    r"touched:(?P<touched>[01])\s+"
    r"layer_on:(?P<layer_on>[01])\s+"
    r"active:(?P<active>[01])\s+"
    r"touch_threshold:(?P<touch_threshold>-?\d+)"
)

# Mid-era edge detector (2026-08-04 style).
EDGE_RE = re.compile(
    r"(?:host_ms:(?P<host_ms>\d+)\s+)?"
    r".*?FSR\s+scan:(?P<scan>\d+)\s+"
    r"t_ms:(?P<t_ms>\d+)\s+"
    r"reading:(?P<reading>-?\d+)\s+"
    r"filtered:(?P<filtered>-?\d+)\s+"
    r"rise:(?P<rise>-?\d+)\s+"
    r"drop:(?P<drop>-?\d+)\s+"
    r"anchor:(?P<anchor>-?\d+)\s+"
    r"touched:(?P<touched>[01])\s+"
    r"layer_on:(?P<layer_on>[01])\s+"
    r"active:(?P<active>[01])\s+"
    r"state:(?P<state>\S+)\s+"
    r"quiet_range:(?P<quiet_range>-?\d+)\s+"
    r"motion_x:(?P<motion_x>-?\d+)\s+"
    r"motion_y:(?P<motion_y>-?\d+)\s+"
    r"motion_recent:(?P<motion_recent>[01])\s+"
    r"touch_jump:(?P<touch_jump>-?\d+)\s+"
    r"reason:(?P<reason>\S+)"
)

# Current Sentinel fixed-width SCAN rows (optional thumb + probe pins).
SENTINEL_RE = re.compile(
    r"(?:host_ms:(?P<host_ms>\d+)\s+)?"
    r".*?FSR\s+SCAN\s+"
    r"scan:\s*(?P<scan>\d+)\s+"
    r"t_ms:\s*(?P<t_ms>\d+)\s+"
    r"r:\s*(?P<reading>-?\d+)\s+"
    r"f:\s*(?P<filtered>-?\d+)\s+"
    r"touch:(?P<touched>[01])\s+"
    r"state:\s*(?P<state>\S+)\s+"
    r"m:\s*(?P<motion_x>-?\d+)\s*,\s*(?P<motion_y>-?\d+)"
    r"(?:\s+thumb:\s*(?P<thumb_reading>-?\d+)/(?P<thumb_touched>[01])@(?P<thumb_pin>\d+))?"
    r"(?:\s+p26:\s*(?P<p26>-?\d+)\s+p28:\s*(?P<p28>-?\d+)\s+p29:\s*(?P<p29>-?\d+))?"
    r"(?:\s+alg:(?P<algorithm>\d+)\s+gen:(?P<generation>\d+))?"
)

# Compact 1 ms backlog flush (see modules/ddyo/fsr_layer/LOGGING.md).
BATCH_RE = re.compile(
    r"(?:host_ms:(?P<host_ms>\d+)\s+)?"
    r".*?FSR\s+BATCH\s+"
    r"n:(?P<n>\d+)\s+"
    r"drop:(?P<drop>\d+)\s+"
    r"alg:(?P<algorithm>\d+)\s+"
    r"gen:(?P<generation>\d+)\s*"
    r"(?P<body>(?:\|[^|\n]+)+)"
)

BATCH_STATE = {"i": "idle", "t": "touch", "r": "recovery"}

SYNC_RE = re.compile(r"host_ms:(\d+)\s+SYNC\s+event:start")

SAMPLE_FIELDNAMES = [
    "sequence",
    "source_line",
    "host_ms",
    "elapsed_ms",
    "scan",
    "t_ms",
    "reading",
    "filtered",
    "reference",
    "trigger",
    "touched",
    "state",
    "layer_on",
    "active",
    "touch_threshold",
    "original_event",
    "motion_x",
    "motion_y",
    "motion_recent",
    "rise",
    "drop",
    "anchor",
    "quiet_range",
    "touch_jump",
    "reason",
    "thumb_reading",
    "thumb_touched",
    "thumb_pin",
    "p26",
    "p28",
    "p29",
    "algorithm",
    "generation",
    "format",
]


@dataclass
class Sample:
    sequence: int
    source_line: int
    host_ms: Optional[int]
    elapsed_ms: int
    scan: int
    t_ms: int
    reading: int
    filtered: Optional[int] = None
    reference: Optional[int] = None
    trigger: Optional[int] = None
    touched: Optional[int] = None
    state: Optional[str] = None
    layer_on: Optional[int] = None
    active: Optional[int] = None
    touch_threshold: Optional[int] = None
    original_event: Optional[str] = None
    motion_x: Optional[int] = None
    motion_y: Optional[int] = None
    motion_recent: Optional[int] = None
    rise: Optional[int] = None
    drop: Optional[int] = None
    anchor: Optional[int] = None
    quiet_range: Optional[int] = None
    touch_jump: Optional[int] = None
    reason: Optional[str] = None
    thumb_reading: Optional[int] = None
    thumb_touched: Optional[int] = None
    thumb_pin: Optional[int] = None
    p26: Optional[int] = None
    p28: Optional[int] = None
    p29: Optional[int] = None
    algorithm: Optional[int] = None
    generation: Optional[int] = None
    format: str = "unknown"


def clean_line(value: str) -> str:
    return ANSI_ESCAPE.sub("", value).rstrip("\r")


def _optional_int(match: re.Match[str], name: str) -> Optional[int]:
    value = match.groupdict().get(name)
    if value is None or value == "":
        return None
    return int(value)


def _optional_str(match: re.Match[str], name: str) -> Optional[str]:
    value = match.groupdict().get(name)
    if value is None or value == "":
        return None
    return value


def _parse_batch_samples(
    cleaned: str, source_line: int
) -> Optional[list[dict[str, object]]]:
    match = BATCH_RE.search(cleaned)
    if not match:
        return None

    host_ms = _optional_int(match, "host_ms")
    algorithm = int(match.group("algorithm"))
    generation = int(match.group("generation"))
    rows: list[dict[str, object]] = []

    for chunk in match.group("body").strip("|").split("|"):
        parts = chunk.split(",")
        if len(parts) not in (8, 13):
            continue
        state_token = parts[5]
        row: dict[str, object] = {
            "source_line": source_line,
            "host_ms": host_ms,
            "scan": int(parts[0]),
            "t_ms": int(parts[1]),
            "reading": int(parts[2]),
            "filtered": int(parts[3]),
            "touched": int(parts[4]),
            "state": BATCH_STATE.get(state_token, state_token),
            "motion_x": int(parts[6]),
            "motion_y": int(parts[7]),
            "algorithm": algorithm,
            "generation": generation,
            "original_event": None,
            "format": "batch",
        }
        if len(parts) == 13:
            row["thumb_reading"] = int(parts[8])
            row["thumb_touched"] = int(parts[9])
            row["p26"] = int(parts[10])
            row["p28"] = int(parts[11])
            row["p29"] = int(parts[12])
        rows.append(row)

    return rows or None


def parse_rows(line: str, source_line: int) -> list[dict[str, object]]:
    """Parse zero or more sample rows from one console line."""
    cleaned = clean_line(line)

    batch_rows = _parse_batch_samples(cleaned, source_line)
    if batch_rows is not None:
        return batch_rows

    match = SENTINEL_RE.search(cleaned)
    if match:
        return [
            {
                "source_line": source_line,
                "host_ms": _optional_int(match, "host_ms"),
                "scan": int(match.group("scan")),
                "t_ms": int(match.group("t_ms")),
                "reading": int(match.group("reading")),
                "filtered": int(match.group("filtered")),
                "touched": int(match.group("touched")),
                "state": match.group("state").rstrip(),
                "motion_x": int(match.group("motion_x")),
                "motion_y": int(match.group("motion_y")),
                "thumb_reading": _optional_int(match, "thumb_reading"),
                "thumb_touched": _optional_int(match, "thumb_touched"),
                "thumb_pin": _optional_int(match, "thumb_pin"),
                "p26": _optional_int(match, "p26"),
                "p28": _optional_int(match, "p28"),
                "p29": _optional_int(match, "p29"),
                "algorithm": _optional_int(match, "algorithm"),
                "generation": _optional_int(match, "generation"),
                "original_event": None,
                "format": "sentinel",
            }
        ]

    match = EDGE_RE.search(cleaned)
    if match:
        return [
            {
                "source_line": source_line,
                "host_ms": _optional_int(match, "host_ms"),
                "scan": int(match.group("scan")),
                "t_ms": int(match.group("t_ms")),
                "reading": int(match.group("reading")),
                "filtered": int(match.group("filtered")),
                "rise": int(match.group("rise")),
                "drop": int(match.group("drop")),
                "anchor": int(match.group("anchor")),
                "touched": int(match.group("touched")),
                "layer_on": int(match.group("layer_on")),
                "active": int(match.group("active")),
                "state": match.group("state"),
                "quiet_range": int(match.group("quiet_range")),
                "motion_x": int(match.group("motion_x")),
                "motion_y": int(match.group("motion_y")),
                "motion_recent": int(match.group("motion_recent")),
                "touch_jump": int(match.group("touch_jump")),
                "reason": match.group("reason"),
                "original_event": None,
                "format": "edge",
            }
        ]

    match = LEGACY_RE.search(cleaned)
    if match:
        event = _optional_str(match, "event")
        return [
            {
                "source_line": source_line,
                "host_ms": _optional_int(match, "host_ms"),
                "scan": int(match.group("scan")),
                "t_ms": int(match.group("t_ms")),
                "reading": int(match.group("reading")),
                "reference": int(match.group("reference")),
                "trigger": int(match.group("trigger")),
                "touched": int(match.group("touched")),
                "layer_on": int(match.group("layer_on")),
                "active": int(match.group("active")),
                "touch_threshold": int(match.group("touch_threshold")),
                "original_event": event.lower() if event else None,
                "format": "legacy",
            }
        ]

    return []


def parse_line(line: str, source_line: int) -> Optional[dict[str, object]]:
    rows = parse_rows(line, source_line)
    return rows[0] if rows else None


def find_sync_host_ms(lines: Iterable[str]) -> Optional[int]:
    for line in lines:
        match = SYNC_RE.search(clean_line(line))
        if match:
            return int(match.group(1))
    return None


def parse_console(path: Path) -> list[Sample]:
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    sync_host_ms = find_sync_host_ms(lines)

    raw_rows: list[dict[str, object]] = []
    for source_line, line in enumerate(lines, 1):
        raw_rows.extend(parse_rows(line, source_line))

    if not raw_rows:
        raise SystemExit(f"no FSR sample rows found in {path}")

    first_host = next(
        (row["host_ms"] for row in raw_rows if row.get("host_ms") is not None),
        None,
    )
    first_t_ms = int(raw_rows[0]["t_ms"])
    origin_host = sync_host_ms if sync_host_ms is not None else first_host

    samples: list[Sample] = []
    previous_touched: Optional[int] = None
    for index, row in enumerate(raw_rows):
        host_ms = row.get("host_ms")
        t_ms = int(row["t_ms"])
        if isinstance(host_ms, int) and origin_host is not None:
            elapsed_ms = host_ms - origin_host
        else:
            elapsed_ms = t_ms - first_t_ms

        touched = row.get("touched")
        original_event = row.get("original_event")
        if original_event is None and isinstance(touched, int):
            if previous_touched == 0 and touched == 1:
                original_event = "touch"
            elif previous_touched == 1 and touched == 0:
                original_event = "release"
        if isinstance(touched, int):
            previous_touched = touched

        field_values = {field.name: None for field in fields(Sample)}
        field_values.update(row)
        field_values["sequence"] = index
        field_values["elapsed_ms"] = elapsed_ms
        field_values["original_event"] = original_event
        samples.append(Sample(**field_values))  # type: ignore[arg-type]

    return samples


def sample_to_row(sample: Sample) -> dict[str, object]:
    row = asdict(sample)
    return {name: "" if row.get(name) is None else row.get(name) for name in SAMPLE_FIELDNAMES}


def write_samples(path: Path, samples: Iterable[Sample]) -> int:
    path.parent.mkdir(parents=True, exist_ok=True)
    count = 0
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=SAMPLE_FIELDNAMES)
        writer.writeheader()
        for sample in samples:
            writer.writerow(sample_to_row(sample))
            count += 1
    return count


def write_events(path: Path, samples: Iterable[Sample]) -> int:
    """Touch/release edges for tools that consume events.csv."""
    fieldnames = [
        "event_index",
        "event",
        "elapsed_ms",
        "source_line",
        "scan",
        "t_ms",
        "reading",
        "filtered",
        "reference",
        "trigger",
        "touched",
        "state",
        "format",
    ]
    path.parent.mkdir(parents=True, exist_ok=True)
    count = 0
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        for sample in samples:
            if sample.original_event not in ("touch", "release"):
                continue
            writer.writerow(
                {
                    "event_index": count,
                    "event": sample.original_event,
                    "elapsed_ms": sample.elapsed_ms,
                    "source_line": sample.source_line,
                    "scan": sample.scan,
                    "t_ms": sample.t_ms,
                    "reading": sample.reading,
                    "filtered": "" if sample.filtered is None else sample.filtered,
                    "reference": "" if sample.reference is None else sample.reference,
                    "trigger": "" if sample.trigger is None else sample.trigger,
                    "touched": "" if sample.touched is None else sample.touched,
                    "state": "" if sample.state is None else sample.state,
                    "format": sample.format,
                }
            )
            count += 1
    return count


def write_replay_samples(path: Path, samples: Iterable[Sample]) -> int:
    """Minimal samples.csv compatible with tools/fsr-replay/replay.py."""
    fieldnames = [
        "source_line",
        "elapsed_ms",
        "video_ms",
        "reading",
        "touch_threshold",
        "event",
        "reference",
        "trigger",
        "touched",
    ]
    path.parent.mkdir(parents=True, exist_ok=True)
    count = 0
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        for sample in samples:
            writer.writerow(
                {
                    "source_line": sample.source_line,
                    "elapsed_ms": sample.elapsed_ms,
                    "video_ms": "",
                    "reading": sample.reading,
                    "touch_threshold": (
                        0 if sample.touch_threshold is None else sample.touch_threshold
                    ),
                    "event": sample.original_event or "sample",
                    "reference": "" if sample.reference is None else sample.reference,
                    "trigger": "" if sample.trigger is None else sample.trigger,
                    "touched": "" if sample.touched is None else sample.touched,
                }
            )
            count += 1
    return count


def summarize(samples: list[Sample], out: TextIO = sys.stdout) -> None:
    formats = sorted({sample.format for sample in samples})
    touches = sum(sample.original_event == "touch" for sample in samples)
    releases = sum(sample.original_event == "release" for sample in samples)
    print(f"rows: {len(samples)}", file=out)
    print(f"formats: {', '.join(formats)}", file=out)
    print(f"scan range: {samples[0].scan} .. {samples[-1].scan}", file=out)
    print(f"t_ms range: {samples[0].t_ms} .. {samples[-1].t_ms}", file=out)
    print(f"touch edges: {touches}", file=out)
    print(f"release edges: {releases}", file=out)


def resolve_input(path: Path) -> Path:
    if path.is_file():
        return path
    for name in (
        "console.timestamped.log",
        "console.log",
        "console.raw.log",
    ):
        candidate = path / name
        if candidate.exists():
            return candidate
    raise SystemExit(f"no console log found under {path}")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Normalize FSR console logs into samples.csv for analysis/replay. "
            "Handles legacy, edge-detector, and Sentinel SCAN formats."
        )
    )
    parser.add_argument(
        "input",
        type=Path,
        help="console log file, or a recording directory containing one",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        help="directory for CSV outputs (default: next to the console log)",
    )
    parser.add_argument(
        "--replay",
        action="store_true",
        help="also write a tools/fsr-replay-compatible samples.csv as replay-samples.csv",
    )
    parser.add_argument(
        "--no-events",
        action="store_true",
        help="skip writing events.csv",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    console_path = resolve_input(args.input)
    output_dir = args.output_dir or console_path.parent
    samples = parse_console(console_path)

    samples_path = output_dir / "samples.csv"
    write_samples(samples_path, samples)
    print(f"wrote {samples_path}")

    if not args.no_events:
        events_path = output_dir / "events.csv"
        event_count = write_events(events_path, samples)
        print(f"wrote {events_path} ({event_count} events)")

    if args.replay:
        replay_path = output_dir / "replay-samples.csv"
        write_replay_samples(replay_path, samples)
        print(f"wrote {replay_path}")

    summarize(samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
