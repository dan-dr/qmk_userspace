"""Truth-aware replay metrics with transition grace."""

from __future__ import annotations

from dataclasses import asdict, dataclass

from common import Sample


@dataclass(frozen=True)
class Metrics:
    rows: int
    mismatch_rows: int
    mismatch_ms: int
    false_on_ms: int
    false_off_ms: int
    false_on_runs_over_250_ms: int
    false_off_runs_over_100_ms: int
    max_false_on_ms: int
    max_false_off_ms: int
    truth_transitions: int
    output_transitions: int

    def rank(self) -> tuple[int, ...]:
        return (
            self.false_on_runs_over_250_ms,
            self.max_false_on_ms,
            self.false_off_runs_over_100_ms,
            self.max_false_off_ms,
            self.false_on_ms + self.false_off_ms,
            abs(self.output_transitions - self.truth_transitions),
        )

    def to_dict(self) -> dict[str, int]:
        return asdict(self)


@dataclass(frozen=True)
class Timeline:
    # Truth, transition, past grace, duration. Independent of detector parameters.
    rows: list[tuple[bool, bool, bool, int]]
    transitions: int


def prepare_timeline(samples: list[Sample], grace_ms: int = 80) -> Timeline:
    if not samples:
        return Timeline([], 0)

    grace_until = samples[0].t_ms + grace_ms
    previous_truth = samples[0].truth
    transitions = 0
    rows = []
    for index, sample in enumerate(samples):
        changed = sample.truth != previous_truth
        if changed:
            transitions += 1
            previous_truth = sample.truth
            grace_until = sample.t_ms + grace_ms
        next_t = samples[index + 1].t_ms if index + 1 < len(samples) else sample.t_ms + 20
        dt_ms = min(1000, max(1, (next_t - sample.t_ms) & 0xFFFFFFFF))
        rows.append((sample.truth, changed, sample.t_ms >= grace_until, dt_ms))
    return Timeline(rows, transitions)


def evaluate(samples: list[Sample], outputs: list[bool], grace_ms: int = 80) -> Metrics:
    return evaluate_prepared(prepare_timeline(samples, grace_ms), outputs)


def evaluate_prepared(timeline: Timeline, outputs: list[bool]) -> Metrics:
    if len(timeline.rows) != len(outputs):
        raise ValueError("sample/output length mismatch")
    if not outputs:
        return Metrics(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)

    previous_output = outputs[0]
    output_transitions = 0
    mismatch_rows = 0
    mismatch_ms = 0
    false_on_ms = 0
    false_off_ms = 0
    false_on_runs: list[int] = []
    false_off_runs: list[int] = []
    current_kind: str | None = None
    current_duration = 0

    def finish_run() -> None:
        nonlocal current_kind, current_duration
        if current_kind == "on":
            false_on_runs.append(current_duration)
        elif current_kind == "off":
            false_off_runs.append(current_duration)
        current_kind = None
        current_duration = 0

    for (truth, changed, eligible, dt_ms), output in zip(timeline.rows, outputs):
        if changed:
            finish_run()
        if output != previous_output:
            output_transitions += 1
            previous_output = output

        if output != truth:
            mismatch_rows += 1
            mismatch_ms += dt_ms
        kind: str | None = None
        if eligible and output != truth:
            kind = "on" if output else "off"
        if kind != current_kind:
            finish_run()
            current_kind = kind
        if kind is not None:
            current_duration += dt_ms
            if kind == "on":
                false_on_ms += dt_ms
            else:
                false_off_ms += dt_ms
    finish_run()

    return Metrics(
        rows=len(outputs),
        mismatch_rows=mismatch_rows,
        mismatch_ms=mismatch_ms,
        false_on_ms=false_on_ms,
        false_off_ms=false_off_ms,
        false_on_runs_over_250_ms=sum(value > 250 for value in false_on_runs),
        false_off_runs_over_100_ms=sum(value > 100 for value in false_off_runs),
        max_false_on_ms=max(false_on_runs, default=0),
        max_false_off_ms=max(false_off_runs, default=0),
        truth_transitions=timeline.transitions,
        output_transitions=output_transitions,
    )
