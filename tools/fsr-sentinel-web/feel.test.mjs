import assert from "node:assert/strict";
import test from "node:test";

import {
  FEEL_AXES,
  FEEL_MAP,
  clampFeelValue,
  feelAxesFor,
  feelNudgeKeys,
  planFeelNudge,
  symptomsForParam,
} from "./feel.mjs";
import { PARAM_ENUMS, PARAM_TITLES, frontendParamHelpFor } from "./param-help.mjs";

const SHARED = ["touch", "release", "drift", "rebound"];

function boundsFromSteps(algorithmKey, axisId, extras = {}) {
  const bounds = { ...extras };
  for (const step of FEEL_MAP[algorithmKey][axisId]) {
    bounds[step.key] ??= { min: -10000, max: 10000 };
  }
  return bounds;
}

function valuesFromSteps(algorithmKey, axisId, seed = 100) {
  const values = {};
  for (const step of FEEL_MAP[algorithmKey][axisId]) {
    values[step.key] = seed;
  }
  return values;
}

test("every algorithm exposes the shared touch, release, drift, and rebound axes", () => {
  for (const algorithm of Object.keys(FEEL_MAP)) {
    const ids = feelAxesFor(algorithm).map((axis) => axis.id);
    for (const axis of SHARED) {
      assert.ok(ids.includes(axis), `${algorithm} missing ${axis}`);
    }
  }
});

test("motion assist is only on detectors that consume trackball motion", () => {
  assert.deepEqual(
    feelAxesFor("v1_dual_cusum").map((axis) => axis.id),
    SHARED,
  );
  assert.deepEqual(
    feelAxesFor("v2_signal_envelope").map((axis) => axis.id),
    SHARED,
  );
  assert.ok(feelAxesFor("v3_motion_envelope").some((axis) => axis.id === "motion"));
  assert.ok(feelAxesFor("atlas_phase_v1").some((axis) => axis.id === "motion"));
  assert.equal(feelAxesFor("unknown").length, 0);
});

test("plus and minus invert the same coordinated nudge", () => {
  const algorithmKey = "v1_dual_cusum";
  const values = valuesFromSteps(algorithmKey, "touch", 80);
  const bounds = boundsFromSteps(algorithmKey, "touch");
  const easier = planFeelNudge({
    algorithmKey, axisId: "touch", direction: 1, values, bounds,
  });
  const harder = planFeelNudge({
    algorithmKey, axisId: "touch", direction: -1, values, bounds,
  });
  assert.deepEqual(
    easier.changes.map((change) => change.to - change.from),
    FEEL_MAP.v1_dual_cusum.touch.map((step) => step.delta),
  );
  assert.deepEqual(
    harder.changes.map((change) => change.to - change.from),
    FEEL_MAP.v1_dual_cusum.touch.map((step) => -step.delta),
  );
});

test("release_floor is inverted so raising it makes lift easier", () => {
  const plan = planFeelNudge({
    algorithmKey: "v2_signal_envelope",
    axisId: "release",
    direction: 1,
    values: { release_drop: 80, release_floor: 90, release_confirm_ms: 40 },
    bounds: boundsFromSteps("v2_signal_envelope", "release"),
  });
  assert.deepEqual(
    Object.fromEntries(plan.changes.map((change) => [change.key, change.to])),
    { release_drop: 75, release_floor: 95, release_confirm_ms: 35 },
  );
});

test("nudge clamps to firmware bounds and skips unknown keys", () => {
  assert.equal(clampFeelValue(12, 1, 10), 10);
  const plan = planFeelNudge({
    algorithmKey: "atlas_phase_v1",
    axisId: "drift",
    direction: 1,
    values: { baseline_tau_ms: 80, leftover: 1 },
    bounds: { baseline_tau_ms: { min: 1, max: 10000 } },
  });
  assert.equal(plan.unavailable, false);
  assert.deepEqual(plan.changes, [
    { key: "baseline_tau_ms", from: 80, to: 1 },
  ]);
});

test("missing mapping is unavailable rather than a no-op change list", () => {
  const plan = planFeelNudge({
    algorithmKey: "v1_dual_cusum",
    axisId: "motion",
    direction: 1,
    values: {},
    bounds: {},
  });
  assert.equal(plan.unavailable, true);
  assert.deepEqual(plan.changes, []);
});

test("feel key lists stay aligned with the live parameter names", () => {
  assert.deepEqual(feelNudgeKeys("v3_motion_envelope", "motion"), [
    "motion_threshold",
    "motion_touch_delta",
    "motion_hold_ms",
    "motion_release_ms",
  ]);
  assert.deepEqual(feelNudgeKeys("atlas_phase_v1", "rebound"), ["retouch_rise"]);
  assert.equal(FEEL_AXES.length, 5);
});

test("param keys map to layer symptoms, and motion is rolling not assist", () => {
  assert.deepEqual(symptomsForParam("atlas_phase_v1", "retouch_rise"), ["after lift"]);
  assert.deepEqual(symptomsForParam("v3_motion_envelope", "motion_release_ms"), [
    "layer off",
    "while rolling",
  ]);
  assert.match(FEEL_AXES.find((axis) => axis.id === "motion").more, /Rolling can enter/);
  assert.match(FEEL_AXES.find((axis) => axis.id === "rebound").more, /Stays off after lift/);
});

test("Atlas enums are named choices, not higher/lower amounts", () => {
  assert.equal(PARAM_TITLES.frontend, "Signal filter");
  assert.equal(PARAM_TITLES.motion_mode, "Rolling the ball");
  assert.deepEqual(
    PARAM_ENUMS.motion_mode.map((item) => item.label),
    [
      "Press only",
      "Rolling can enter",
      "Rolling can hold",
      "Enter and hold",
      "Rolling alone can enter",
      "Rolling alone can hold",
      "Rolling alone can enter and hold",
    ],
  );
  assert.match(PARAM_ENUMS.frontend[0].detail, /as-is/);
  assert.equal(frontendParamHelpFor(0).unused, true);
  assert.match(frontendParamHelpFor(2).raise, /more samples/);
});