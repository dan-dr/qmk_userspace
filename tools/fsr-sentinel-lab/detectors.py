"""Fresh causal integer Sentinel successor candidates."""

from __future__ import annotations

from dataclasses import dataclass

from common import Sample


@dataclass(frozen=True)
class V2Params:
    center_rate: int = 20
    touch_delta: int = 90
    touch_confirm_ms: int = 80
    peak_decay: int = 40
    release_drop: int = 80
    release_floor_margin: int = 90
    release_confirm_ms: int = 40
    recovery_blank_ms: int = 100
    gap_release_ms: int = 200


@dataclass(frozen=True)
class V3Params:
    center_rate: int = 30
    touch_delta: int = 70
    touch_confirm_ms: int = 80
    peak_decay: int = 5
    release_drop: int = 220
    release_floor_margin: int = 30
    release_confirm_ms: int = 40
    recovery_blank_ms: int = 100
    gap_release_ms: int = 200
    motion_threshold: int = 6
    motion_touch_delta: int = 30
    motion_hold_ms: int = 20
    motion_release_extra_ms: int = 40


class Median3:
    def __init__(self) -> None:
        self.values = [0, 0, 0]
        self.count = 0
        self.next = 0

    def step(self, reading: int) -> int:
        self.values[self.next] = reading
        self.next = (self.next + 1) % 3
        self.count = min(3, self.count + 1)
        return sorted(self.values[:self.count])[self.count // 2]


class V2Detector:
    """Adaptive floor plus a decaying peak envelope and hysteresis."""

    IDLE = 0
    TOUCHED = 1
    RECOVERY = 2

    def __init__(self, params: V2Params) -> None:
        self.params = params
        self.median = Median3()
        # Evidence is capped at one 20 ms scan. Both rates are fixed per trial.
        self.center_steps = tuple(self.rate_step(params.center_rate, dt) for dt in range(21))
        self.peak_steps = tuple(self.rate_step(params.peak_decay, dt) for dt in range(21))
        self.state = self.IDLE
        self.initialized = False
        self.center_q8 = 0
        self.peak_q8 = 0
        self.touch_anchor = 0
        self.prior_t_ms = 0
        self.touch_evidence_ms = 0
        self.release_evidence_ms = 0
        self.recovery_started_ms = 0

    @staticmethod
    def rate_step(rate: int, dt_ms: int) -> int:
        return max(1, rate * dt_ms * 256 // 20)

    def motion_recent(self, sample: Sample) -> bool:
        return False

    def observe(self, sample: Sample) -> None:
        del sample

    def touch_threshold(self, sample: Sample) -> int:
        return self.params.touch_delta

    def release_confirm(self, sample: Sample) -> int:
        return self.params.release_confirm_ms

    def step(self, sample: Sample) -> bool:
        return self.step_filtered(sample, self.median.step(sample.reading))

    def step_filtered(self, sample: Sample, filtered: int) -> bool:
        """Advance with the causal Median3 value for this sample."""
        self.observe(sample)
        if not self.initialized:
            self.initialized = True
            self.center_q8 = filtered << 8
            self.peak_q8 = filtered << 8
            self.prior_t_ms = sample.t_ms
            return False


        dt_ms = (sample.t_ms - self.prior_t_ms) & 0xFFFFFFFF
        self.prior_t_ms = sample.t_ms
        if dt_ms == 0:
            dt_ms = 1
        gap = dt_ms > self.params.gap_release_ms
        evidence_ms = dt_ms if dt_ms < 20 else 20

        if gap:
            self.touch_evidence_ms = 0
            self.release_evidence_ms = 0
            if self.state == self.TOUCHED:
                self.state = self.RECOVERY
                self.recovery_started_ms = sample.t_ms

        if self.state == self.IDLE:
            target = filtered << 8
            limit = self.center_steps[evidence_ms]
            difference = target - self.center_q8
            if difference > limit:
                difference = limit
            elif difference < -limit:
                difference = -limit
            self.center_q8 += difference
            residual = filtered - (self.center_q8 >> 8)
            if residual >= self.touch_threshold(sample):
                self.touch_evidence_ms = min(65535, self.touch_evidence_ms + evidence_ms)
            else:
                self.touch_evidence_ms = 0
            if self.touch_evidence_ms >= self.params.touch_confirm_ms:
                self.state = self.TOUCHED
                self.touch_anchor = self.center_q8 >> 8
                self.peak_q8 = filtered << 8
                self.touch_evidence_ms = 0
                self.release_evidence_ms = 0
        elif self.state == self.TOUCHED:
            target = filtered << 8
            if target >= self.peak_q8:
                self.peak_q8 = target
            else:
                self.peak_q8 = max(target, self.peak_q8 - self.peak_steps[evidence_ms])
            drop = (self.peak_q8 >> 8) - filtered
            near_floor = filtered <= self.touch_anchor + self.params.release_floor_margin
            if drop >= self.params.release_drop or near_floor:
                self.release_evidence_ms = min(65535, self.release_evidence_ms + evidence_ms)
            else:
                self.release_evidence_ms = 0
            if self.release_evidence_ms >= self.release_confirm(sample):
                self.state = self.RECOVERY
                self.recovery_started_ms = sample.t_ms
                self.release_evidence_ms = 0
        elif ((sample.t_ms - self.recovery_started_ms) & 0xFFFFFFFF) >= self.params.recovery_blank_ms:
            self.state = self.IDLE
            self.center_q8 = filtered << 8
            self.peak_q8 = filtered << 8
            self.touch_evidence_ms = 0
            self.release_evidence_ms = 0

        return self.state == self.TOUCHED


class V3Detector(V2Detector):
    """V2 with bounded motion-assisted onset and release confirmation."""

    def __init__(self, params: V3Params) -> None:
        super().__init__(params)
        self.params = params
        self.motion_until_ms = 0
        self.motion_seen = False

    def observe(self, sample: Sample) -> None:
        motion = abs(sample.motion_x) + abs(sample.motion_y)
        if motion >= self.params.motion_threshold:
            self.motion_until_ms = (sample.t_ms + self.params.motion_hold_ms) & 0xFFFFFFFF
            self.motion_seen = True

    def motion_recent(self, sample: Sample) -> bool:
        return self.motion_seen and ((self.motion_until_ms - sample.t_ms) & 0xFFFFFFFF) < 0x80000000

    def touch_threshold(self, sample: Sample) -> int:
        return self.params.motion_touch_delta if self.motion_recent(sample) else self.params.touch_delta

    def release_confirm(self, sample: Sample) -> int:
        if self.motion_recent(sample):
            return self.params.release_confirm_ms + self.params.motion_release_extra_ms
        return self.params.release_confirm_ms


def replay(detector: V2Detector, samples: list[Sample]) -> list[bool]:
    return [detector.step(sample) for sample in samples]
