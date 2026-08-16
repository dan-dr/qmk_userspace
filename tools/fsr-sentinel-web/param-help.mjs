/** Short UI copy for live firmware algorithms. Keyed by algorithm key, then param key. */
export const ALGORITHM_HELP = {
  v1_dual_cusum:
    "Layer on from a rising press, off from a drop, then a short mute after lift.",
  v2_signal_envelope:
    "Layer on above the idle floor, off when the signal falls back toward that press.",
  v3_motion_envelope:
    "Same as v2, plus rolling the ball can turn the layer on or keep it on.",
  atlas_phase_v1:
    "Layer on from a rise, off from a fall; rolling can enter or hold, with or without a press.",
};

/** Human titles for knobs whose firmware names are jargon. */
export const PARAM_TITLES = {
  frontend: "Signal filter",
  frontend_param: "Filter amount",
  motion_mode: "Rolling the ball",
};

/**
 * Named choices for integer enums. The number is just an ID.
 *
 * @type {Record<string, { value: number, label: string, detail: string }[]>}
 */
export const PARAM_ENUMS = {
  frontend: [
    {
      value: 0,
      label: "Raw",
      detail: "Use the sensor as-is. Layer on/off is fastest, also the noisiest.",
    },
    {
      value: 1,
      label: "Average",
      detail: "Averages the last few samples. Quieter, a bit slower to notice a press or lift.",
    },
    {
      value: 2,
      label: "Median",
      detail: "Throws out spike noise. Quieter, a bit slower to notice a press or lift.",
    },
    {
      value: 3,
      label: "Rate limit",
      detail: "Caps how fast the signal can jump. Softens shocks; layer changes a little later.",
    },
    {
      value: 4,
      label: "Smooth fade",
      detail: "Slowly follows the sensor. Calmest, most lag before the layer turns on or off.",
    },
  ],
  motion_mode: [
    {
      value: 0,
      label: "Press only",
      detail: "Rolling the ball does not turn the layer on or keep it on. Press only.",
    },
    {
      value: 1,
      label: "Rolling can enter",
      detail: "Rolling plus a light press can turn the layer on. It will not keep it on by itself.",
    },
    {
      value: 2,
      label: "Rolling can hold",
      detail: "Rolling can keep the layer on once you are in. You still need a press to enter.",
    },
    {
      value: 3,
      label: "Enter and hold",
      detail: "Rolling can turn the layer on and keep it on, with a light press.",
    },
    {
      value: 5,
      label: "Rolling alone can enter",
      detail: "Rolling the ball, with no press, can turn the layer on. It will not keep it on after the ball stops.",
    },
    {
      value: 6,
      label: "Rolling alone can hold",
      detail: "Rolling with no press can keep the layer on. You still need a press (or another enter mode) to get in.",
    },
    {
      value: 7,
      label: "Rolling alone can enter and hold",
      detail: "Rolling the ball, with no press, can turn the layer on and keep it on while it moves.",
    },
  ],
};

/**
 * @param {string} paramKey
 * @returns {{ value: number, label: string, detail: string }[] | null}
 */
export function enumOptionsFor(paramKey) {
  return PARAM_ENUMS[paramKey] ?? null;
}

/**
 * Filter amount means different things depending on the chosen signal filter.
 *
 * @param {number} frontendValue
 * @returns {{ raise: string, lower: string, unused?: boolean }}
 */
export function frontendParamHelpFor(frontendValue) {
  if (frontendValue === 0) {
    return {
      unused: true,
      raise: "Unused while the filter is Raw.",
      lower: "Pick Average, Median, Rate limit, or Smooth fade first.",
    };
  }
  if (frontendValue === 1 || frontendValue === 2) {
    return {
      raise: "Looks at more samples. Quieter, slower layer on/off.",
      lower: "Looks at fewer samples. Snappier, noisier.",
    };
  }
  if (frontendValue === 3) {
    return {
      raise: "Allows faster jumps. Layer can snap sooner.",
      lower: "Caps jumps more. Softer, slower layer on/off.",
    };
  }
  return {
    raise: "Follows the sensor more slowly. More lag.",
    lower: "Follows faster. Snappier layer on/off.",
  };
}

/**
 * Raise/lower describe the mouse layer, not the detector internals.
 *
 * @typedef {{ raise: string, lower: string, symptoms?: string[] }} ParamHelp
 * @type {Record<string, Record<string, ParamHelp>>}
 */
export const PARAM_HELP = {
  v1_dual_cusum: {
    center_rate: {
      raise: "Idle creep is less likely to keep the layer on.",
      lower: "A slow idle shift can leave the layer stuck on.",
    },
    recovery_blank_ms: {
      raise: "After lift, the layer stays off longer.",
      lower: "A bounce right after lift can turn the layer back on.",
    },
    release_drift: {
      raise: "Layer stays on until you lift more clearly.",
      lower: "A smaller lift turns the layer off.",
    },
    release_score: {
      raise: "Layer stays on after you lift.",
      lower: "Layer turns off sooner when you lift.",
    },
    score_leak: {
      raise: "A weak leftover press is forgotten; fewer false ons.",
      lower: "A weak leftover press can still turn the layer on.",
    },
    touch_drift: {
      raise: "Needs a firmer press to turn the layer on.",
      lower: "A light press — or idle noise — can turn the layer on.",
    },
    touch_score: {
      raise: "Needs a clearer press to turn the layer on.",
      lower: "A smaller press turns the layer on.",
    },
  },

  v2_signal_envelope: {
    center_rate: {
      raise: "Idle creep is less likely to keep the layer on.",
      lower: "A slow idle shift can leave the layer stuck on.",
    },
    touch_delta: {
      raise: "Needs a firmer press to turn the layer on.",
      lower: "A light press — or idle noise — can turn the layer on.",
    },
    touch_confirm_ms: {
      raise: "A brief poke won't turn the layer on.",
      lower: "A short press can turn the layer on.",
    },
    peak_decay: {
      raise: "Once you stop pressing, the layer can turn off.",
      lower: "Layer can stay on after the press settles.",
    },
    release_drop: {
      raise: "Layer stays on until you lift more clearly.",
      lower: "A smaller lift turns the layer off.",
    },
    release_floor: {
      raise: "Layer turns off even if you don't fully unload.",
      lower: "Must return closer to rest before the layer turns off.",
    },
    release_confirm_ms: {
      raise: "A brief lift won't turn the layer off.",
      lower: "A short lift turns the layer off.",
    },
    recovery_blank_ms: {
      raise: "After lift, the layer stays off longer.",
      lower: "A bounce right after lift can turn the layer back on.",
    },
    gap_release_ms: {
      symptoms: ["layer off"],
      raise: "A USB hitch is less likely to force the layer off.",
      lower: "A short hitch can turn the layer off.",
    },
  },

  v3_motion_envelope: {
    center_rate: {
      raise: "Idle creep is less likely to keep the layer on.",
      lower: "A slow idle shift can leave the layer stuck on.",
    },
    touch_delta: {
      raise: "Without rolling, needs a firmer press to enter.",
      lower: "Without rolling, a light press can turn the layer on.",
    },
    touch_confirm_ms: {
      raise: "A brief poke won't turn the layer on.",
      lower: "A short press can turn the layer on.",
    },
    peak_decay: {
      raise: "Once you stop pressing, the layer can turn off.",
      lower: "Layer can stay on after the press settles.",
    },
    release_drop: {
      raise: "Layer stays on until you lift more clearly.",
      lower: "A smaller lift turns the layer off.",
    },
    release_floor: {
      raise: "Layer turns off even if you don't fully unload.",
      lower: "Must return closer to rest before the layer turns off.",
    },
    release_confirm_ms: {
      raise: "A brief lift won't turn the layer off.",
      lower: "A short lift turns the layer off.",
    },
    recovery_blank_ms: {
      raise: "After lift, the layer stays off longer.",
      lower: "A bounce right after lift can turn the layer back on.",
    },
    gap_release_ms: {
      symptoms: ["layer off"],
      raise: "A USB hitch is less likely to force the layer off.",
      lower: "A short hitch can turn the layer off.",
    },
    motion_threshold: {
      raise: "Only a real roll counts; tiny jitter won't enter/hold.",
      lower: "Tiny ball jitter can turn the layer on or keep it on.",
    },
    motion_touch_delta: {
      raise: "Even while rolling, still need a firm press to enter.",
      lower: "Rolling plus a light press turns the layer on.",
    },
    motion_hold_ms: {
      raise: "After a flick, the layer still treats you as rolling.",
      lower: "The roll stops counting as soon as the ball stops.",
    },
    motion_release_ms: {
      raise: "Layer stays on while you roll the ball.",
      lower: "Layer can turn off even while the ball is moving.",
    },
  },

  atlas_phase_v1: {
    frontend: {
      symptoms: ["layer on", "layer off"],
      raise: "Pick a named filter in the menu. This is not a higher/lower amount.",
      lower: "Raw is fastest. Smooth fade is calmest and slowest.",
    },
    frontend_param: {
      symptoms: ["layer on", "layer off"],
      raise: "Depends on the signal filter: more samples, faster jumps, or slower fade.",
      lower: "Depends on the signal filter: fewer samples, tighter cap, or faster fade.",
    },
    cadence_ms: {
      symptoms: ["layer on", "layer off"],
      raise: "Checks less often; layer on/off can lag.",
      lower: "Checks more often; layer reacts sooner.",
    },
    gap_ms: {
      symptoms: ["layer off"],
      raise: "A USB hitch is less likely to force the layer off.",
      lower: "A short hitch can turn the layer off.",
    },
    motion_mode: {
      raise: "Pick how rolling the ball may enter or hold the layer. This is not a higher/lower amount.",
      lower: "Press only, rolling with a light press, or rolling alone with no press.",
    },
    motion_window_ms: {
      raise: "A roll from a moment ago still counts.",
      lower: "Only a roll happening now counts.",
    },
    motion_force_floor: {
      raise: "In press+roll modes, still need a firmer press. Unused when rolling alone.",
      lower: "In press+roll modes, a lighter press plus rolling can enter. Unused when rolling alone.",
    },
    motion_threshold: {
      raise: "Only a real roll counts; tiny jitter is ignored.",
      lower: "Tiny ball jitter can count as rolling.",
    },
    baseline_tau_ms: {
      raise: "Idle catch-up is slower; creep can leave the layer on.",
      lower: "Idle catch-up is faster; layer can let go when you stop.",
    },
    excursion_ms: {
      symptoms: ["layer on", "layer off"],
      raise: "Looks further back; slower to enter or leave.",
      lower: "Looks at the latest peak/floor; snappier on/off.",
    },
    onset_rise: {
      raise: "Needs a sharper press to turn the layer on.",
      lower: "A smaller rise can turn the layer on.",
    },
    release_fall: {
      raise: "Layer stays on until you lift more clearly.",
      lower: "A smaller drop turns the layer off.",
    },
    onset_residual: {
      raise: "Needs more force (without a roll) to enter.",
      lower: "A light press can turn the layer on.",
    },
    release_residual: {
      raise: "Must unload further before the layer turns off.",
      lower: "Layer turns off without a full unload.",
    },
    onset_dwell_ms: {
      raise: "A brief poke won't turn the layer on.",
      lower: "A short press can turn the layer on.",
    },
    release_dwell_ms: {
      raise: "A brief lift won't turn the layer off.",
      lower: "A short lift turns the layer off.",
    },
    retouch_rise: {
      raise: "A bounce after lift won't turn the layer back on.",
      lower: "A bounce after lift can turn the layer back on.",
    },
  },
};

/**
 * @param {string | undefined} algorithmKey
 * @param {string | undefined} paramKey
 * @returns {ParamHelp | null}
 */
export function paramHelpFor(algorithmKey, paramKey) {
  if (!algorithmKey || !paramKey) return null;
  return PARAM_HELP[algorithmKey]?.[paramKey] ?? null;
}
