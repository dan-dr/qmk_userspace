#!/usr/bin/env python3
"""Tests for FSR console log normalization."""

from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from normalize import parse_console, parse_line, parse_rows, write_samples


LEGACY = (
    "host_ms:1785755198591 Bastard Keyboards:Charybdis (4x6) Splinky:1: "
    "FSR scan:113894 t_ms:2282255 reading:3081 reference:3080 trigger:3230 "
    "touched:0 layer_on:0 active:1 touch_threshold:150"
)
EDGE = (
    "Bastard Keyboards:Charybdis (4x6) Splinky:1: FSR scan:494797 t_ms:849976 "
    "reading:2534 filtered:2534 rise:1 drop:2 anchor:2534 touched:0 layer_on:0 "
    "active:1 state:idle quiet_range:4 motion_x:0 motion_y:0 motion_recent:0 "
    "touch_jump:30 reason:none"
)
SENTINEL = (
    "Bastard Keyboards:Charybdis (4x6) Splinky:1: FSR SCAN scan:   95265 "
    "t_ms:  132511 r:2702 f:2702 touch:0 state:idle     m:   0,   0 "
    "thumb: 900/1@29 p26:2702 p28:  12 p29: 876"
)
SENTINEL_TOUCH = (
    "Bastard Keyboards:Charybdis (4x6) Splinky:1: FSR SCAN scan:   95280 "
    "t_ms:  132531 r:2800 f:2790 touch:1 state:touch    m:   1,  -2 "
    "thumb: 910/1@28 p26:2800 p28: 910 p29: 900 alg:2 gen:4"
)
BATCH = (
    "Bastard Keyboards:Charybdis (4x6) Splinky:1: "
    "FSR BATCH n:2 drop:0 alg:1 gen:3 "
    "|95265,132511,2702,2702,0,i,0,0,900,1,2702,12,876"
    "|95266,132512,2800,2790,1,t,1,-2,910,1,2800,910,900"
)


class NormalizeTests(unittest.TestCase):
    def test_parse_legacy(self) -> None:
        row = parse_line(LEGACY, 3)
        assert row is not None
        self.assertEqual(row["format"], "legacy")
        self.assertEqual(row["scan"], 113894)
        self.assertEqual(row["reading"], 3081)
        self.assertEqual(row["reference"], 3080)
        self.assertEqual(row["host_ms"], 1785755198591)

    def test_parse_edge(self) -> None:
        row = parse_line(EDGE, 1)
        assert row is not None
        self.assertEqual(row["format"], "edge")
        self.assertEqual(row["filtered"], 2534)
        self.assertEqual(row["state"], "idle")
        self.assertEqual(row["rise"], 1)

    def test_parse_sentinel(self) -> None:
        row = parse_line(SENTINEL, 1)
        assert row is not None
        self.assertEqual(row["format"], "sentinel")
        self.assertEqual(row["scan"], 95265)
        self.assertEqual(row["reading"], 2702)
        self.assertEqual(row["filtered"], 2702)
        self.assertEqual(row["touched"], 0)
        self.assertEqual(row["state"], "idle")
        self.assertEqual(row["thumb_reading"], 900)
        self.assertEqual(row["p28"], 12)

    def test_parse_batch(self) -> None:
        rows = parse_rows(BATCH, 9)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["format"], "batch")
        self.assertEqual(rows[0]["scan"], 95265)
        self.assertEqual(rows[0]["t_ms"], 132511)
        self.assertEqual(rows[0]["state"], "idle")
        self.assertEqual(rows[0]["p28"], 12)
        self.assertEqual(rows[0]["algorithm"], 1)
        self.assertEqual(rows[1]["touched"], 1)
        self.assertEqual(rows[1]["state"], "touch")
        self.assertEqual(rows[1]["motion_x"], 1)
        self.assertEqual(rows[1]["motion_y"], -2)
        self.assertEqual(rows[1]["generation"], 3)

    def test_touch_edge_inference(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "console.log"
            path.write_text(SENTINEL + "\n" + SENTINEL_TOUCH + "\n", encoding="utf-8")
            samples = parse_console(path)
        self.assertEqual(len(samples), 2)
        self.assertIsNone(samples[0].original_event)
        self.assertEqual(samples[1].original_event, "touch")
        self.assertEqual(samples[1].elapsed_ms, 20)
        self.assertEqual(samples[1].algorithm, 2)
        self.assertEqual(samples[1].generation, 4)

    def test_write_samples_roundtrip_headers(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "console.log"
            path.write_text(SENTINEL + "\n", encoding="utf-8")
            samples = parse_console(path)
            out = Path(directory) / "samples.csv"
            count = write_samples(out, samples)
            self.assertEqual(count, 1)
            text = out.read_text(encoding="utf-8")
            self.assertIn("reading,filtered,reference,trigger,touched,state", text)
            self.assertIn("95265", text)


if __name__ == "__main__":
    unittest.main()
