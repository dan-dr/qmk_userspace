/**
 * Shared feel axes for every live Sentinel. The buttons stay the same;
 * only the parameter mapping changes with the active algorithm.
 *
 * Direction +1 is the named layer effect (easier to enter, easier to leave,
 * less stuck, rolling can enter/hold, bounce stays off).
 */

/**
 * @typedef {{
 *   id: string,
 *   title: string,
 *   summary: string,
 *   less: string,
 *   more: string,
 *   tag: string,
 * }} FeelAxis
 * @typedef {{ key: string, delta: number }} FeelStep
 */

/** @type {FeelAxis[]} */
export const FEEL_AXES = [
  {
    id: "touch",
    title: "Layer on",
    tag: "layer on",
    summary: "How easily a press turns the mouse layer on.",
    less: "Firmer to enter",
    more: "Lighter to enter",
  },
  {
    id: "release",
    title: "Layer off",
    tag: "layer off",
    summary: "How easily lifting turns the mouse layer off.",
    less: "Stays on after lift",
    more: "Off when you lift",
  },
  {
    id: "drift",
    title: "Stuck on",
    tag: "stuck on",
    summary: "Layer staying on after you stopped, from idle creep.",
    less: "Idle can keep it on",
    more: "Lets go when you stop",
  },
  {
    id: "motion",
    title: "While rolling",
    tag: "while rolling",
    summary: "Whether moving the ball turns the layer on or keeps it on with less press.",
    less: "Ignore the roll",
    more: "Rolling can enter / hold",
  },
  {
    id: "rebound",
    title: "After lift",
    tag: "after lift",
    summary: "Whether a bounce right after lift turns the layer back on.",
    less: "Bounce can re-enter",
    more: "Stays off after lift",
  },
];

const V2_SIGNAL = {
  touch: [
    { key: "touch_delta", delta: -5 },
    { key: "touch_confirm_ms", delta: -5 },
  ],
  release: [
    { key: "release_drop", delta: -5 },
    { key: "release_floor", delta: 5 },
    { key: "release_confirm_ms", delta: -5 },
  ],
  drift: [
    { key: "center_rate", delta: 5 },
    { key: "peak_decay", delta: 5 },
  ],
  rebound: [{ key: "recovery_blank_ms", delta: 10 }],
};

/** @type {Record<string, Partial<Record<string, FeelStep[]>>>} */
export const FEEL_MAP = {
  v1_dual_cusum: {
    touch: [
      { key: "touch_drift", delta: -3 },
      { key: "touch_score", delta: -5 },
    ],
    release: [
      { key: "release_score", delta: -5 },
      { key: "release_drift", delta: -2 },
    ],
    drift: [
      { key: "center_rate", delta: 5 },
      { key: "score_leak", delta: 1 },
    ],
    rebound: [{ key: "recovery_blank_ms", delta: 10 }],
  },
  v2_signal_envelope: { ...V2_SIGNAL },
  v3_motion_envelope: {
    ...V2_SIGNAL,
    touch: [
      ...V2_SIGNAL.touch,
      { key: "motion_touch_delta", delta: -3 },
    ],
    release: [
      ...V2_SIGNAL.release,
      { key: "motion_release_ms", delta: -5 },
    ],
    motion: [
      { key: "motion_threshold", delta: -1 },
      { key: "motion_touch_delta", delta: -3 },
      { key: "motion_hold_ms", delta: 5 },
      { key: "motion_release_ms", delta: 5 },
    ],
  },
  atlas_phase_v1: {
    touch: [
      { key: "onset_rise", delta: -3 },
      { key: "onset_residual", delta: -5 },
    ],
    release: [
      { key: "release_fall", delta: -3 },
      { key: "release_residual", delta: -5 },
      { key: "release_dwell_ms", delta: -1 },
    ],
    drift: [{ key: "baseline_tau_ms", delta: -100 }],
    motion: [
      { key: "motion_threshold", delta: -1 },
      { key: "motion_force_floor", delta: -2 },
      { key: "motion_window_ms", delta: 5 },
    ],
    rebound: [{ key: "retouch_rise", delta: 3 }],
  },
};

/**
 * @param {string | undefined} algorithmKey
 * @returns {FeelAxis[]}
 */
export function feelAxesFor(algorithmKey) {
  const mapped = FEEL_MAP[algorithmKey] ?? {};
  return FEEL_AXES.filter((axis) => (mapped[axis.id] ?? []).length > 0);
}

/**
 * @param {string | undefined} algorithmKey
 * @param {string} axisId
 * @returns {string[]}
 */
export function feelNudgeKeys(algorithmKey, axisId) {
  return (FEEL_MAP[algorithmKey]?.[axisId] ?? []).map((step) => step.key);
}

/**
 * @param {string | undefined} algorithmKey
 * @param {string} paramKey
 * @returns {string[]}
 */
export function symptomsForParam(algorithmKey, paramKey) {
  const mapped = FEEL_MAP[algorithmKey] ?? {};
  return FEEL_AXES
    .filter((axis) => (mapped[axis.id] ?? []).some((step) => step.key === paramKey))
    .map((axis) => axis.tag);
}

/**
 * @param {number} value
 * @param {number} min
 * @param {number} max
 */
export function clampFeelValue(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

/**
 * @param {{
 *   algorithmKey: string | undefined,
 *   axisId: string,
 *   direction: number,
 *   values: Record<string, number>,
 *   bounds: Record<string, { min: number, max: number }>,
 * }} input
 * @returns {{
 *   unavailable: boolean,
 *   changes: { key: string, from: number, to: number }[],
 * }}
 */
export function planFeelNudge({ algorithmKey, axisId, direction, values, bounds }) {
  const steps = FEEL_MAP[algorithmKey]?.[axisId];
  if (!steps?.length) return { unavailable: true, changes: [] };
  const sign = direction < 0 ? -1 : 1;
  const changes = [];
  for (const step of steps) {
    const from = values[step.key];
    const bound = bounds[step.key];
    if (!Number.isFinite(from) || !bound) continue;
    const to = clampFeelValue(from + step.delta * sign, bound.min, bound.max);
    if (to !== from) changes.push({ key: step.key, from, to });
  }
  return { unavailable: false, changes };
}
