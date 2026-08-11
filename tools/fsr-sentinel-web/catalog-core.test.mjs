import assert from "node:assert/strict";
import test from "node:test";

import {
  atlasFirmwareValues,
  editableConfig,
  headerMap,
  jointCoverage,
  jointRecall,
  parseCandidate,
  parseCsvLine,
  parseParams,
  validateCandidateLine,
  validateHeader,
} from "./catalog-core.mjs";

test("CSV parser handles quoted commas and escaped quotes", () => {
  assert.deepEqual(parseCsvLine('1,"two,three","four""five"'), [
    "1", "two,three", 'four"five',
  ]);
  assert.throws(() => parseCsvLine('1,"unterminated'), /multiline CSV is unsupported/);
});

test("candidate parser preserves every editable config dimension", () => {
  const header = [
    "candidate_id", "parent_id", "stage", "family", "frontend",
    "frontend_param", "cadence_ms", "gap_ms", "motion_mode",
    "motion_window_ms", "motion_force_floor", "motion_threshold", "params",
    "non_degenerate", "touch_coverage_permille", "release_coverage_permille",
    "contact_recall_permille", "release_recall_permille",
    "event_precision_permille", "output_transitions", "false_on_ms", "false_off_ms",
  ].join(",");
  const line = [
    "222903", "2", "broad", "bidirectional_excursion_latch", "causal_mean",
    "17", "2", "80", "3", "73", "58", "8",
    "frontend_param=17;motion_window_ms=73;motion_force_floor=58;motion_threshold=8;p0=4806;p1=128;p2=5;p3=66;p4=205;p5=197;p6=9;p7=25;p8=5;p9=0",
    "0", "699", "354", "684", "736", "457", "3931", "100", "200",
  ].join(",");
  const candidate = parseCandidate(line, headerMap(header));
  assert.equal(candidate.id, 222903);
  assert.equal(candidate.family, "bidirectional_excursion_latch");
  assert.deepEqual(candidate.config.p, [4806, 128, 5, 66, 205, 197, 9, 25, 5, 0]);
  assert.equal(jointRecall(candidate), 684);
  assert.equal(jointCoverage(candidate), 354);
  const editable = editableConfig(candidate);
  editable.p[2] = 42;
  assert.equal(candidate.config.p[2], 5, "editor copy must not mutate frozen evidence");
  assert.deepEqual(atlasFirmwareValues(editable), [
    1, 17, 2, 80, 3, 73, 58, 8, 4806, 128, 42, 66, 205, 197, 9, 25, 5,
  ]);
});

test("firmware import rejects families without an Atlas Phase mapping", () => {
  assert.throws(
    () => atlasFirmwareValues({ family: "adaptive_schmitt" }),
    /Only bidirectional excursion latch configs map/,
  );
});

test("parameter parser ignores malformed items without losing signed values", () => {
  assert.deepEqual(parseParams("p0=10;bad;p1=-7;p2=nope"), { p0: 10, p1: -7 });
});

test("strict catalogue validation accepts BOM and rejects malformed rows", () => {
  const header = `\uFEFF${[
    "candidate_id", "parent_id", "stage", "family", "frontend",
    "frontend_param", "cadence_ms", "gap_ms", "motion_mode",
    "motion_window_ms", "motion_force_floor", "motion_threshold", "params",
    "non_degenerate", "touch_coverage_permille", "release_coverage_permille",
    "contact_recall_permille", "release_recall_permille", "event_precision_permille",
    "output_transitions", "false_on_ms", "false_off_ms",
  ].join(",")}`;
  const columns = headerMap(header);
  validateHeader(columns);
  const params = Array.from({ length: 10 }, (_, index) => `p${index}=${index}`).join(";");
  const fields = [
    "1", "0", "broad", "adaptive_schmitt", "raw", "1", "20", "80",
    "0", "20", "5", "1", params, "0", "1000", "1000", "1000", "1000",
    "1000", "2", "0", "0",
  ];
  assert.doesNotThrow(() => validateCandidateLine(fields.join(","), columns));
  fields[0] = "not-a-number";
  assert.throws(
    () => validateCandidateLine(fields.join(","), columns),
    /Invalid integer in candidate_id/,
  );
});
