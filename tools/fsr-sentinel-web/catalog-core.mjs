export const FAMILY_PARAM_LABELS = {
  fixed_threshold_control: [
    "On threshold", "Hysteresis", "On dwell", "Off dwell",
  ],
  adaptive_schmitt: [
    "Baseline time constant", "On residual", "Off residual", "On dwell", "Off dwell",
  ],
  dual_rate_ewma: [
    "Fast time constant", "Slow time constant", "On separation", "Off separation",
    "On dwell", "Off dwell",
  ],
  bounded_cusum: [
    "Baseline time constant", "Residual allowance", "Evidence scale", "On evidence",
    "Off evidence", "Evidence leak", "Off dwell",
  ],
  duration_constrained_hmm: [
    "Baseline time constant", "Touched residual center", "Emission scale",
    "Off-to-on transition penalty", "On-to-off transition penalty",
    "Minimum off duration", "Minimum on duration",
  ],
  alpha_beta_state_space: [
    "Level gain", "Velocity gain", "On innovation", "Off innovation", "On dwell",
    "Off dwell", "Velocity retention", "Touched level time constant",
  ],
  multiscale_haar_bank: [
    "Base window", "On edge", "Release edge", "Hold level", "On dwell", "Off dwell",
    "Baseline time constant",
  ],
  matched_template_bank: [
    "Template window", "On score", "Release score", "Hold level", "On level",
    "Baseline time constant", "On dwell", "Off dwell",
  ],
  robust_standardized_residual: [
    "Baseline window", "Recent window", "Minimum scale", "On standardized score",
    "Off standardized score", "On dwell", "Off dwell",
  ],
  preisach_relay_bank: [
    "Baseline time constant", "First relay threshold", "Relay spacing", "On relay count",
    "Off relay count", "Relay hysteresis", "On dwell", "Off dwell",
  ],
  asymmetric_baseline_envelope: [
    "Upward baseline time constant", "Downward baseline time constant", "On residual",
    "Off residual", "Envelope decay", "Envelope hold", "On dwell", "Off dwell",
  ],
  hybrid_multifeature_score_fsm: [
    "Baseline time constant", "Level scale", "Slope scale", "Contrast scale", "On score",
    "Release score", "Feature window", "On dwell", "Off dwell",
  ],
  release_rebound_quarantine_fsm: [
    "Baseline time constant", "On residual", "Off residual", "Quarantine", "On dwell",
    "Off dwell", "Motion retouch rise", "Force-only retouch rise", "Quiet rearm ceiling",
  ],
  causal_lower_quantile_envelope: [
    "Baseline window", "Lower quantile", "On residual", "Off residual",
    "Envelope time constant", "On dwell", "Off dwell",
  ],
  bidirectional_excursion_latch: [
    "Unloaded baseline time constant", "Excursion window", "Onset rise from floor",
    "Release fall from peak", "Onset residual", "Release residual", "Onset dwell",
    "Release dwell", "Motion retouch rise",
  ],
};

export const FRONTENDS = [
  "raw", "causal_mean", "causal_median", "slew_limited_level", "exponential",
];

export const REQUIRED_HEADERS = [
  "candidate_id", "parent_id", "stage", "family", "frontend",
  "frontend_param", "cadence_ms", "gap_ms", "motion_mode",
  "motion_window_ms", "motion_force_floor", "motion_threshold", "params",
  "non_degenerate", "touch_coverage_permille", "release_coverage_permille",
  "contact_recall_permille", "release_recall_permille",
  "event_precision_permille", "output_transitions", "false_on_ms", "false_off_ms",
];

const INTEGER_HEADERS = REQUIRED_HEADERS.filter((name) => ![
  "stage", "family", "frontend", "params",
].includes(name));

export function parseCsvLine(line) {
  const values = [];
  let value = "";
  let quoted = false;
  for (let index = 0; index < line.length; index += 1) {
    const character = line[index];
    if (character === '"') {
      if (quoted && line[index + 1] === '"') {
        value += '"';
        index += 1;
      } else {
        quoted = !quoted;
      }
    } else if (character === "," && !quoted) {
      values.push(value);
      value = "";
    } else {
      value += character;
    }
  }
  if (quoted) throw new Error("Unterminated quoted field; multiline CSV is unsupported");
  values.push(value);
  return values;
}

export function headerMap(headerLine) {
  return new Map(parseCsvLine(headerLine).map((name, index) => [
    index === 0 ? name.replace(/^\uFEFF/, "") : name,
    index,
  ]));
}

export function validateHeader(columns) {
  const missing = REQUIRED_HEADERS.filter((name) => !columns.has(name));
  if (missing.length) throw new Error(`Missing required columns: ${missing.join(", ")}`);
}

function field(values, columns, name) {
  const index = columns.get(name);
  return index === undefined ? "" : values[index] ?? "";
}

function integer(values, columns, name) {
  const parsed = Number.parseInt(field(values, columns, name), 10);
  return Number.isFinite(parsed) ? parsed : 0;
}

export function parseParams(text) {
  const result = {};
  for (const item of text.split(";")) {
    const split = item.indexOf("=");
    if (split < 1) continue;
    const key = item.slice(0, split);
    const value = Number.parseInt(item.slice(split + 1), 10);
    if (Number.isFinite(value)) result[key] = value;
  }
  return result;
}

export function validateCandidateLine(line, columns) {
  const values = parseCsvLine(line);
  for (const name of INTEGER_HEADERS) {
    if (!/^-?\d+$/.test(field(values, columns, name))) {
      throw new Error(`Invalid integer in ${name}`);
    }
  }
  const family = field(values, columns, "family");
  if (!Object.hasOwn(FAMILY_PARAM_LABELS, family)) {
    throw new Error(`Unknown family ${family || "(empty)"}`);
  }
  const frontend = field(values, columns, "frontend");
  if (!FRONTENDS.includes(frontend)) {
    throw new Error(`Unknown frontend ${frontend || "(empty)"}`);
  }
  const params = parseParams(field(values, columns, "params"));
  for (let index = 0; index < 10; index += 1) {
    if (!Object.hasOwn(params, `p${index}`)) {
      throw new Error(`Missing or invalid p${index} in params`);
    }
  }
}

export function parseCandidate(line, columns) {
  const values = parseCsvLine(line);
  const params = parseParams(field(values, columns, "params"));
  const p = Array.from({ length: 10 }, (_, index) => params[`p${index}`] ?? 0);
  return {
    id: integer(values, columns, "candidate_id"),
    parentId: integer(values, columns, "parent_id"),
    stage: field(values, columns, "stage"),
    family: field(values, columns, "family"),
    frontend: field(values, columns, "frontend"),
    config: {
      frontendParam: integer(values, columns, "frontend_param"),
      cadenceMs: integer(values, columns, "cadence_ms"),
      gapMs: integer(values, columns, "gap_ms"),
      motionMode: integer(values, columns, "motion_mode"),
      motionWindowMs: integer(values, columns, "motion_window_ms"),
      motionForceFloor: integer(values, columns, "motion_force_floor"),
      motionThreshold: integer(values, columns, "motion_threshold"),
      p,
    },
    metrics: {
      nonDegenerate: integer(values, columns, "non_degenerate") === 1,
      touchCoverage: integer(values, columns, "touch_coverage_permille"),
      releaseCoverage: integer(values, columns, "release_coverage_permille"),
      contactRecall: integer(values, columns, "contact_recall_permille"),
      releaseRecall: integer(values, columns, "release_recall_permille"),
      precision: integer(values, columns, "event_precision_permille"),
      outputTransitions: integer(values, columns, "output_transitions"),
      falseOnMs: integer(values, columns, "false_on_ms"),
      falseOffMs: integer(values, columns, "false_off_ms"),
    },
  };
}

export function editableConfig(candidate) {
  return {
    sourceCandidateId: candidate.id,
    family: candidate.family,
    frontend: candidate.frontend,
    ...structuredClone(candidate.config),
  };
}

export function atlasFirmwareValues(config) {
  if (config.family !== "bidirectional_excursion_latch") {
    throw new Error("Only bidirectional excursion latch configs map to Atlas Phase v1");
  }
  const frontend = FRONTENDS.indexOf(config.frontend);
  if (frontend < 0) throw new Error(`Unknown frontend ${config.frontend}`);
  const values = [
    frontend,
    config.frontendParam,
    config.cadenceMs,
    config.gapMs,
    config.motionMode,
    config.motionWindowMs,
    config.motionForceFloor,
    config.motionThreshold,
    ...config.p.slice(0, 9),
  ];
  if (values.length !== 17 || values.some((value) => !Number.isInteger(value))) {
    throw new Error("Atlas Phase v1 requires exactly 17 integer parameters");
  }
  return values;
}

export function jointRecall(candidate) {
  return Math.min(candidate.metrics.contactRecall, candidate.metrics.releaseRecall);
}

export function jointCoverage(candidate) {
  return Math.min(candidate.metrics.touchCoverage, candidate.metrics.releaseCoverage);
}
