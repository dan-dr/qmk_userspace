"""Replay invariants on synthetic inputs. No captured recordings required."""

import random
import unittest
from dataclasses import replace

from detectors import V2Detector, V2Params, V3Detector, V3Params, replay
from metrics import evaluate, evaluate_prepared, prepare_timeline
from search import candidates_v2, candidates_v3, prepare, run_search, score, search_session
from synthetic import generate


class SearchTests(unittest.TestCase):
    def setUp(self):
        self.data = {"wrap": generate(11), "drift": generate(3)}

    def test_prepared_matches_streaming_detector_per_dataset(self):
        prepared = prepare(self.data)
        for detector, params in [(V2Detector, V2Params()), (V3Detector, V3Params())]:
            expected = {
                name: evaluate(samples, replay(detector(params), samples))
                for name, samples in self.data.items()
            }
            self.assertEqual(score(detector, params, prepared), expected)
            self.assertEqual(score(detector, params, prepared), expected)
        # Captured with the original streaming implementation. Includes a timer wrap.
        self.assertEqual(
            score(V2Detector, V2Params(), prepared)["wrap"].rank(),
            (0, 0, 3, 2160, 5460, 0),
        )
        self.assertEqual(
            score(V3Detector, V3Params(), prepared)["wrap"].rank(),
            (0, 0, 2, 2860, 4320, 2),
        )

    def test_parallel_search_preserves_both_rankings_and_ties(self):
        rng = random.Random(44)
        v2 = list(candidates_v2(rng, 27))
        v3 = list(candidates_v3(rng, v2, 31))
        with search_session(self.data, jobs=2) as search:
            for detector, candidates in [(V2Detector, v2), (V3Detector, v3)]:
                serial = run_search(detector, iter(candidates), self.data, keep=5)
                parallel = search(detector, iter(candidates), keep=5)
                self.assertEqual(serial, parallel)
        tied = run_search(V2Detector, iter(v2), {"short": generate(2, 1)}, keep=10, jobs=2)
        for entries in tied.values():
            self.assertEqual([p for _, p, _ in entries], v2[:10])

    def test_duration_clipping_grace_and_truth_boundaries(self):
        sample = generate(1, 1)[0]
        samples = [replace(sample, t_ms=t, truth=truth) for t, truth in [
            (0, False), (0, False), (80, False), (2500, True), (2580, True),
        ]]
        metrics = evaluate(samples, [True, True, True, False, False])
        self.assertEqual(metrics.mismatch_ms, 1181)
        self.assertEqual(metrics.false_on_ms, 1000)
        self.assertEqual(metrics.false_off_ms, 20)
        self.assertEqual(metrics.truth_transitions, 1)
        self.assertEqual(metrics.output_transitions, 1)

    def test_empty_and_invalid_inputs(self):
        self.assertEqual(evaluate([], []).rows, 0)
        with self.assertRaisesRegex(ValueError, "length mismatch"):
            evaluate_prepared(prepare_timeline([]), [False])
        with self.assertRaisesRegex(ValueError, "jobs"):
            run_search(V2Detector, [V2Params()], self.data, jobs=0)


if __name__ == "__main__":
    unittest.main()
