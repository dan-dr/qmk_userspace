#!/usr/bin/env python3

from __future__ import annotations

import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))

from detectors import DetectorInput, ShockDetector, ShockState  # noqa: E402
from replay import compare_current, load_labels, load_scans, replay, score_labels  # noqa: E402


VIDEO_SESSION = ROOT / "fsr-recordings/2026-08-02-video-run1"
SUPPLEMENTAL_SESSION = ROOT / "fsr-recordings/2026-08-02-run1"
LABELS = HERE / "labels.csv"


class ReplayGoldenTests(unittest.TestCase):
    def test_video_parser_reconstructs_all_scans(self) -> None:
        scans = load_scans(VIDEO_SESSION)
        self.assertEqual(len(scans), 4371)
        self.assertEqual(sum(scan.original_event == "touch" for scan in scans), 25)
        self.assertEqual(sum(scan.original_event == "release" for scan in scans), 24)

    def test_current_detector_reproduces_video_firmware(self) -> None:
        rows = replay(load_scans(VIDEO_SESSION), "current")
        comparison = compare_current(rows)
        self.assertEqual(comparison["state_transition_mismatches"], 0)
        self.assertEqual(comparison["state_mismatches"], 0)
        self.assertEqual(sum(row.output.event == "touch" for row in rows), 25)
        self.assertEqual(sum(row.output.event == "release" for row in rows), 24)

    def test_supplemental_parser_keeps_every_scan(self) -> None:
        scans = load_scans(SUPPLEMENTAL_SESSION)
        self.assertEqual(len(scans), 6884)
        self.assertEqual(scans[-1].nominal_ms, 137660)


class ShockDetectorUnitTests(unittest.TestCase):
    def _arm(self, detector: ShockDetector, reading: int = 3000) -> None:
        for _ in range(16):
            detector.step(DetectorInput(reading))
        self.assertEqual(detector.state, ShockState.IDLE)

    def test_single_positive_spike_does_not_touch(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        outputs = [
            detector.step(DetectorInput(reading))
            for reading in (3000, 3200, 3000, 3000, 3000)
        ]
        self.assertFalse(any(output.event == "touch" for output in outputs))

    def test_negative_shock_enters_recovery_without_touch(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        output = detector.step(DetectorInput(2800))
        self.assertEqual(output.state, ShockState.RECOVERY.value)
        self.assertFalse(output.touched)

    def test_manual_calibration_restarts_stable_acquisition(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        detector.step(DetectorInput(3200))
        output = detector.step(DetectorInput(3200, manual_calibration=True))
        self.assertEqual(output.state, ShockState.UNARMED.value)
        self.assertFalse(output.touched)
        for _ in range(15):
            output = detector.step(DetectorInput(3200))
        self.assertEqual(output.state, ShockState.IDLE.value)

    def test_gradual_touch_is_not_learned_as_drift(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        outputs = [detector.step(DetectorInput(3060)) for _ in range(20)]
        self.assertTrue(any(output.event == "touch" for output in outputs))

    def test_release_undershoot_does_not_replace_anchor(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        for _ in range(3):
            output = detector.step(DetectorInput(3300))
        self.assertEqual(output.event, "touch")
        output = detector.step(DetectorInput(2500))
        self.assertEqual(output.event, "release")
        self.assertEqual(output.recovery_anchor, 3000)
        self.assertEqual(output.state, ShockState.RECOVERY.value)

    def test_strong_consecutive_touch_works_during_recovery_tail(self) -> None:
        detector = ShockDetector()
        self._arm(detector)
        for _ in range(3):
            detector.step(DetectorInput(3300))
        detector.step(DetectorInput(2500))
        for _ in range(20):
            detector.step(DetectorInput(2600))
        self.assertEqual(detector.state, ShockState.RECOVERY_TAIL)
        outputs = [detector.step(DetectorInput(3400)) for _ in range(4)]
        self.assertTrue(any(output.event == "touch" for output in outputs))


class CandidateCaptureTests(unittest.TestCase):
    def test_candidate_does_not_activate_in_high_confidence_idle(self) -> None:
        scans = load_scans(VIDEO_SESSION)
        rows = replay(scans, "shock")
        labels = load_labels(LABELS, VIDEO_SESSION.name)
        scored = score_labels(rows, labels)["intervals"]
        self.assertTrue(scored)
        self.assertTrue(all(interval["touched_scans"] == 0 for interval in scored))

    def test_candidate_is_not_stuck_at_end(self) -> None:
        for session in (VIDEO_SESSION, SUPPLEMENTAL_SESSION):
            with self.subTest(session=session.name):
                rows = replay(load_scans(session), "shock")
                self.assertFalse(rows[-1].output.touched)


if __name__ == "__main__":
    unittest.main()
