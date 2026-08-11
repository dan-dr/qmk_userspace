#!/usr/bin/env python3
"""Integer FSR detector models used by the offline replay harness."""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass
from enum import Enum
from typing import Deque, Optional


def _median(values: list[int]) -> int:
    ordered = sorted(values)
    middle = len(ordered) // 2
    if len(ordered) % 2:
        return ordered[middle]
    return (ordered[middle - 1] + ordered[middle]) // 2


def _window_is_quiet(values: Deque[int], count: int, value_range: int, max_step: int) -> bool:
    if len(values) < count:
        return False
    recent = list(values)[-count:]
    return max(recent) - min(recent) <= value_range and all(
        abs(current - previous) <= max_step
        for previous, current in zip(recent, recent[1:])
    )


@dataclass(frozen=True)
class DetectorInput:
    reading: int
    threshold: int = 150
    manual_calibration: bool = False


@dataclass(frozen=True)
class DetectorOutput:
    touched: bool
    state: str
    reference: Optional[int]
    trigger: Optional[int]
    event: Optional[str] = None
    reason: Optional[str] = None
    recovery_anchor: Optional[int] = None
    recovery_level: Optional[int] = None
    touch_score: int = 0


class CurrentDetector:
    """Replay model of the rolling-reference firmware decision logic."""

    def __init__(
        self,
        sample_count: int = 10,
        consecutive_count: int = 2,
        release_threshold: int = 150,
        timeout_scans: int = 60 * 50,
    ) -> None:
        self.sample_count = sample_count
        self.consecutive_count = consecutive_count
        self.release_threshold = release_threshold
        self.timeout_scans = timeout_scans
        self.samples = [0] * sample_count
        self.sample_index = 0
        self.reference: Optional[int] = None
        self.threshold = 150
        self.touched = False
        self.consecutive = 0
        self.touch_scans = 0

    @staticmethod
    def _clamp_adc(value: int) -> int:
        return min(4095, max(0, value))

    def _trigger(self) -> Optional[int]:
        if self.reference is None:
            return None
        return self._clamp_adc(self.reference + self.threshold)

    def _release_trigger(self) -> Optional[int]:
        trigger = self._trigger()
        if trigger is None:
            return None
        release = self._clamp_adc(trigger - self.release_threshold)
        if release >= trigger:
            release = trigger - 1 if trigger > 0 else 0
        return release

    def _seed(self, reading: int) -> None:
        self.samples = [reading] * self.sample_count
        self.sample_index = 0
        self.reference = reading
        self.consecutive = 0

    def _add_reference_sample(self, reading: int) -> None:
        self.samples[self.sample_index] = reading
        self.sample_index = (self.sample_index + 1) % self.sample_count
        self.reference = _median(self.samples)

    def step(self, value: DetectorInput) -> DetectorOutput:
        self.threshold = value.threshold
        reading = value.reading

        if value.manual_calibration:
            self.touched = False
            self.touch_scans = 0
            self._seed(reading)
            return self._output(reason="manual_calibration")

        if self.reference is None:
            self._seed(reading)
            return self._output(reason="connect")

        event: Optional[str] = None
        reason: Optional[str] = None
        add_reference = False
        trigger = self._trigger()
        release_trigger = self._release_trigger()
        assert trigger is not None and release_trigger is not None

        if not self.touched:
            if reading >= trigger:
                self.consecutive = min(self.consecutive + 1, self.consecutive_count)
                if self.consecutive >= self.consecutive_count:
                    self.consecutive = 0
                    self.touched = True
                    self.touch_scans = 0
                    event = "touch"
                    reason = "consecutive_threshold"
            else:
                self.consecutive = 0
                add_reference = True
        elif reading <= release_trigger:
            self.touched = False
            self.consecutive = 0
            self.touch_scans = 0
            event = "release"
            reason = "release_threshold"
            add_reference = True
        else:
            self.touch_scans += 1
            if self.timeout_scans > 0 and self.touch_scans >= self.timeout_scans:
                self._seed(reading)
                self.touched = False
                self.touch_scans = 0
                event = "release"
                reason = "timeout"

        output = self._output(event=event, reason=reason)
        if add_reference:
            self._add_reference_sample(reading)
        return output

    def _output(
        self, event: Optional[str] = None, reason: Optional[str] = None
    ) -> DetectorOutput:
        return DetectorOutput(
            touched=self.touched,
            state="touched" if self.touched else "idle",
            reference=self.reference,
            trigger=self._trigger(),
            event=event,
            reason=reason,
        )


class ShockState(str, Enum):
    UNARMED = "unarmed"
    IDLE = "idle"
    TOUCHED = "touched"
    RECOVERY = "recovery"
    RECOVERY_TAIL = "recovery_tail"


@dataclass(frozen=True)
class ShockConfig:
    startup_window: int = 16
    startup_range: int = 20
    startup_max_step: int = 8
    fast_delta: int = 120
    slow_guard: int = 35
    slow_score_limit: int = 400
    slow_score_leak: int = 25
    shock_delta: int = 80
    gentle_release_delta: int = 25
    gentle_release_scans: int = 3
    idle_band_low: int = -30
    idle_band_high: int = 40
    idle_quiet_window: int = 8
    recovery_min_scans: int = 8
    recovery_window: int = 8
    recovery_range: int = 40
    recovery_max_step: int = 20
    tail_quiet_scans: int = 75
    strict_anchor_delta: int = 225
    strict_anchor_scans: int = 3
    secondary_level_delta: int = 120
    secondary_anchor_delta: int = 80
    secondary_scans: int = 2
    secondary_rise: int = 100


class ShockDetector:
    """First integer replay candidate from the independent Oracle analysis."""

    def __init__(self, config: ShockConfig = ShockConfig()) -> None:
        self.config = config
        self.state = ShockState.UNARMED
        self.raw_window: Deque[int] = deque(maxlen=3)
        self.signal_window: Deque[int] = deque(maxlen=16)
        self.fast_window: Deque[bool] = deque(maxlen=3)
        self.release_window: Deque[bool] = deque(maxlen=config.gentle_release_scans)
        self.baseline_q8: Optional[int] = None
        self.frozen_baseline: Optional[int] = None
        self.touch_score = 0
        self.recovery_anchor: Optional[int] = None
        self.recovery_trough: Optional[int] = None
        self.recovery_level_q8: Optional[int] = None
        self.recovery_window: Deque[int] = deque(maxlen=config.recovery_window)
        self.recovery_scans_since_shock = 0
        self.strict_anchor_count = 0
        self.secondary_count = 0
        self.tail_quiet_count = 0

    def _filtered(self, reading: int) -> int:
        self.raw_window.append(reading)
        return _median(list(self.raw_window))

    def _clear_touch_evidence(self) -> None:
        self.fast_window.clear()
        self.release_window.clear()
        self.touch_score = 0
        self.strict_anchor_count = 0
        self.secondary_count = 0

    def _enter_unarmed(self) -> None:
        self.state = ShockState.UNARMED
        self.signal_window.clear()
        self.baseline_q8 = None
        self.frozen_baseline = None
        self.recovery_anchor = None
        self.recovery_trough = None
        self.recovery_level_q8 = None
        self.recovery_window.clear()
        self.recovery_scans_since_shock = 0
        self.tail_quiet_count = 0
        self._clear_touch_evidence()

    def _enter_recovery(self, anchor: int, reading: int, filtered: int) -> None:
        self.state = ShockState.RECOVERY
        self.recovery_anchor = anchor
        self.recovery_trough = reading
        self.recovery_level_q8 = None
        self.recovery_window.clear()
        self.recovery_window.append(filtered)
        self.recovery_scans_since_shock = 0
        self.tail_quiet_count = 0
        self.frozen_baseline = None
        self._clear_touch_evidence()

    def _touch(self, baseline: int, reason: str) -> DetectorOutput:
        self.frozen_baseline = baseline
        self.state = ShockState.TOUCHED
        self._clear_touch_evidence()
        return self._output(event="touch", reason=reason)

    @staticmethod
    def _move_q8(current_q8: int, target: int, down_q8: int, up_q8: int) -> int:
        difference_q8 = (target << 8) - current_q8
        return current_q8 + min(up_q8, max(-down_q8, difference_q8))

    def _stable_window(self, count: int, value_range: int, max_step: int) -> bool:
        return _window_is_quiet(self.signal_window, count, value_range, max_step)

    def step(self, value: DetectorInput) -> DetectorOutput:
        reading = value.reading
        filtered = self._filtered(reading)
        self.signal_window.append(filtered)

        if value.manual_calibration:
            was_touched = self.state == ShockState.TOUCHED
            self._enter_unarmed()
            self.raw_window.clear()
            self.raw_window.append(reading)
            self.signal_window.append(reading)
            return self._output(event="release" if was_touched else None,
                                reason="manual_calibration")

        if self.state == ShockState.UNARMED:
            if self._stable_window(
                self.config.startup_window,
                self.config.startup_range,
                self.config.startup_max_step,
            ):
                recent = list(self.signal_window)[-self.config.startup_window :]
                self.baseline_q8 = _median(recent) << 8
                self.state = ShockState.IDLE
                self._clear_touch_evidence()
                return self._output(reason="stable_baseline_acquired")
            return self._output()

        if self.state == ShockState.IDLE:
            assert self.baseline_q8 is not None
            baseline = self.baseline_q8 >> 8
            residual = filtered - baseline

            if reading <= baseline - self.config.shock_delta:
                self._enter_recovery(baseline, reading, filtered)
                return self._output(reason="idle_negative_shock")

            self.fast_window.append(residual >= self.config.fast_delta)
            fast_touch = len(self.fast_window) == 3 and sum(self.fast_window) >= 2

            if residual > self.config.slow_guard:
                self.touch_score = min(
                    self.config.slow_score_limit,
                    self.touch_score + residual - self.config.slow_guard,
                )
            else:
                self.touch_score = max(0, self.touch_score - self.config.slow_score_leak)

            if fast_touch:
                return self._touch(baseline, "fast_delta")
            if self.touch_score >= self.config.slow_score_limit:
                return self._touch(baseline, "slow_score")

            if (
                self.touch_score == 0
                and self.config.idle_band_low <= residual <= self.config.idle_band_high
                and self._stable_window(
                    self.config.idle_quiet_window,
                    self.config.startup_range,
                    self.config.startup_max_step,
                )
            ):
                self.baseline_q8 = self._move_q8(
                    self.baseline_q8, filtered, down_q8=32, up_q8=256
                )
            return self._output()

        if self.state == ShockState.TOUCHED:
            assert self.frozen_baseline is not None
            gentle = filtered <= self.frozen_baseline + self.config.gentle_release_delta
            self.release_window.append(gentle)
            shock_release = reading <= self.frozen_baseline - self.config.shock_delta
            gentle_release = (
                len(self.release_window) == self.config.gentle_release_scans
                and all(self.release_window)
            )
            if shock_release or gentle_release:
                anchor = self.frozen_baseline
                reason = "shock_release" if shock_release else "gentle_release"
                self._enter_recovery(anchor, reading, filtered)
                return self._output(event="release", reason=reason)
            return self._output()

        if self.state == ShockState.RECOVERY:
            assert self.recovery_anchor is not None
            assert self.recovery_trough is not None
            self.recovery_window.append(filtered)
            if reading < self.recovery_trough:
                self.recovery_trough = reading
                self.recovery_scans_since_shock = 0
            else:
                self.recovery_scans_since_shock += 1

            if filtered >= self.recovery_anchor + self.config.strict_anchor_delta:
                self.strict_anchor_count += 1
            else:
                self.strict_anchor_count = 0

            if self.recovery_scans_since_shock >= self.config.recovery_min_scans:
                if self.strict_anchor_count >= self.config.strict_anchor_scans:
                    return self._touch(self.recovery_anchor, "recovery_anchor_excursion")
                if _window_is_quiet(
                    self.recovery_window,
                    self.config.recovery_window,
                    self.config.recovery_range,
                    self.config.recovery_max_step,
                ):
                    self.recovery_level_q8 = _median(list(self.recovery_window)) << 8
                    self.state = ShockState.RECOVERY_TAIL
                    self.tail_quiet_count = 0
                    return self._output(reason="recovery_tail_acquired")
            return self._output()

        assert self.state == ShockState.RECOVERY_TAIL
        assert self.recovery_anchor is not None
        assert self.recovery_level_q8 is not None
        recovery_level = self.recovery_level_q8 >> 8

        if reading <= recovery_level - self.config.shock_delta:
            self._enter_recovery(self.recovery_anchor, reading, filtered)
            return self._output(reason="tail_negative_shock")

        recent = list(self.signal_window)
        rise = filtered - recent[-4] if len(recent) >= 4 else 0
        secondary = (
            filtered >= recovery_level + self.config.secondary_level_delta
            and filtered >= self.recovery_anchor + self.config.secondary_anchor_delta
            and rise >= self.config.secondary_rise
        )
        self.secondary_count = self.secondary_count + 1 if secondary else 0
        if self.secondary_count >= self.config.secondary_scans:
            return self._touch(recovery_level, "secondary_excursion")

        self.recovery_level_q8 = self._move_q8(
            self.recovery_level_q8, filtered, down_q8=256, up_q8=1024
        )
        locally_quiet = _window_is_quiet(
            self.signal_window,
            self.config.recovery_window,
            self.config.recovery_range,
            self.config.recovery_max_step,
        )
        close_to_level = abs(filtered - (self.recovery_level_q8 >> 8)) <= self.config.recovery_range
        self.tail_quiet_count = self.tail_quiet_count + 1 if locally_quiet and close_to_level else 0
        if self.tail_quiet_count >= self.config.tail_quiet_scans:
            self.baseline_q8 = self.recovery_level_q8
            self.state = ShockState.IDLE
            self.recovery_anchor = None
            self.recovery_trough = None
            self.recovery_level_q8 = None
            self.recovery_window.clear()
            self.tail_quiet_count = 0
            self._clear_touch_evidence()
            return self._output(reason="tail_rearmed")
        return self._output()

    def _output(
        self, event: Optional[str] = None, reason: Optional[str] = None
    ) -> DetectorOutput:
        if self.state == ShockState.TOUCHED:
            reference = self.frozen_baseline
        elif self.state == ShockState.IDLE and self.baseline_q8 is not None:
            reference = self.baseline_q8 >> 8
        elif self.recovery_level_q8 is not None:
            reference = self.recovery_level_q8 >> 8
        else:
            reference = self.recovery_anchor
        return DetectorOutput(
            touched=self.state == ShockState.TOUCHED,
            state=self.state.value,
            reference=reference,
            trigger=reference + self.config.fast_delta if reference is not None else None,
            event=event,
            reason=reason,
            recovery_anchor=self.recovery_anchor,
            recovery_level=(
                self.recovery_level_q8 >> 8
                if self.recovery_level_q8 is not None
                else None
            ),
            touch_score=self.touch_score,
        )
