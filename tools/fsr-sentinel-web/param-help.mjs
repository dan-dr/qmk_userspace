/** Short UI copy for live firmware algorithms. Keyed by algorithm key, then param key. */
export const ALGORITHM_HELP = {
  v1_dual_cusum:
    "Frozen dual CUSUM: accumulates upward residual for touch, downward steps for release, then blanks briefly.",
  v2_signal_envelope:
    "Signal-only adaptive envelope: confirms a rise above the idle floor, then releases on drop from peak or return near the touch anchor.",
  v3_motion_envelope:
    "Same envelope as v2, plus trackball motion that can ease onset and delay release confirmation.",
  atlas_phase_v1:
    "Experimental bidirectional phase latch with selectable front end, cadence, motion assist, and frozen baseline while touched.",
};

/**
 * @typedef {{ summary: string, raise: string, lower: string }} ParamHelp
 * @type {Record<string, Record<string, ParamHelp>>}
 */
export const PARAM_HELP = {
  v1_dual_cusum: {
    center_rate: {
      summary: "How fast the idle Q8 baseline tracks the filtered ADC while untouched (counts per 20 ms).",
      raise: "Follows idle drift sooner; fewer stuck-high baselines, more risk of eating a slow press.",
      lower: "Baseline stays put longer; stabler idle, slower recovery after a load shift.",
    },
    recovery_blank_ms: {
      summary: "Forced idle blank after release before a new touch can start.",
      raise: "Longer mute after lift; fewer rebound false touches, slower retouch.",
      lower: "Faster re-arm; snappier retouch, more rebound chatter.",
    },
    release_drift: {
      summary: "ADC drop that must be exceeded before downward steps count toward release.",
      raise: "Ignores small down-steps; harder / slower to release.",
      lower: "Counts smaller down-steps; easier / earlier release.",
    },
    release_score: {
      summary: "Negative CUSUM score needed to leave touched.",
      raise: "Needs more down-evidence; holds touch longer.",
      lower: "Releases with less drop; earlier offs, more flicker.",
    },
    score_leak: {
      summary: "How fast both CUSUM scores decay each 20 ms when evidence is weak.",
      raise: "Forgets weak evidence quickly; fewer slow false ons/offs.",
      lower: "Keeps partial evidence longer; more sensitive, stickier scores.",
    },
    touch_drift: {
      summary: "ADC residual above baseline that must be exceeded before upward evidence accrues.",
      raise: "Needs a stronger press; fewer idle false touches, later onset.",
      lower: "Counts smaller rises; earlier onset, more idle noise.",
    },
    touch_score: {
      summary: "Positive CUSUM score needed to enter touched.",
      raise: "Needs more up-evidence; later / firmer touch.",
      lower: "Touches with less rise; earlier ons, more false starts.",
    },
  },

  v2_signal_envelope: {
    center_rate: {
      summary: "Idle floor slew rate toward the filtered signal (ADC per 20 ms).",
      raise: "Floor tracks idle sooner; less drift false-touch, can absorb slow presses.",
      lower: "Floor moves slowly; stabler idle threshold, slower settle after shifts.",
    },
    touch_delta: {
      summary: "Filtered residual above the idle floor that starts touch confirmation.",
      raise: "Harder to start touch; fewer false ons, later onset.",
      lower: "Easier onset; earlier touch, more idle noise.",
    },
    touch_confirm_ms: {
      summary: "How long the residual must stay above touch_delta before touch latches.",
      raise: "Longer debounce on; ignores spikes, slower presses.",
      lower: "Faster latch; snappier onset, more spike false ons.",
    },
    peak_decay: {
      summary: "How fast the touched peak envelope falls when the signal drops (ADC per 20 ms).",
      raise: "Peak decays quickly; drop-from-peak release becomes easier.",
      lower: "Peak hangs high; needs a deeper drop to release from peak.",
    },
    release_drop: {
      summary: "Drop from the decaying peak that counts as release evidence.",
      raise: "Needs a deeper fall from peak; holds longer.",
      lower: "Smaller peak drops count; earlier release.",
    },
    release_floor: {
      summary: "Margin above the frozen touch anchor; reading at or below this counts as near-floor release.",
      raise: "Near-floor release allows a higher resting reading; easier release path.",
      lower: "Must return closer to (or below) the anchor; harder near-floor release.",
    },
    release_confirm_ms: {
      summary: "How long release conditions must hold before leaving touched.",
      raise: "Longer off debounce; fewer brief false offs.",
      lower: "Faster release; snappier lift, more chatter.",
    },
    recovery_blank_ms: {
      summary: "Blank after release before idle tracking / new touch can start.",
      raise: "Longer post-release mute; fewer rebounds.",
      lower: "Faster re-arm; quicker retouch, more rebound.",
    },
    gap_release_ms: {
      summary: "Scan pause that forces a synthetic release into recovery.",
      raise: "Tolerates longer stalls before forced release.",
      lower: "Short USB/scan gaps force release sooner.",
    },
  },

  v3_motion_envelope: {
    center_rate: {
      summary: "Idle floor slew rate toward the filtered signal (ADC per 20 ms).",
      raise: "Floor tracks idle sooner; less drift false-touch.",
      lower: "Floor moves slowly; stabler idle, slower settle.",
    },
    touch_delta: {
      summary: "Onset residual when recent trackball motion is absent.",
      raise: "Harder force-only onset.",
      lower: "Easier force-only onset.",
    },
    touch_confirm_ms: {
      summary: "Dwell above the active touch threshold before latch.",
      raise: "Longer on debounce.",
      lower: "Faster on latch.",
    },
    peak_decay: {
      summary: "Touched peak fall rate when the signal drops (ADC per 20 ms).",
      raise: "Peak decays faster; easier drop-from-peak release.",
      lower: "Peak hangs; needs a deeper drop.",
    },
    release_drop: {
      summary: "Drop from peak that counts toward release.",
      raise: "Holds until a deeper fall.",
      lower: "Releases on smaller peak drops.",
    },
    release_floor: {
      summary: "Margin above the touch anchor for near-floor release.",
      raise: "Easier near-floor release path.",
      lower: "Must return closer to the anchor.",
    },
    release_confirm_ms: {
      summary: "Base dwell for release confirmation (before motion extras).",
      raise: "Longer off debounce.",
      lower: "Faster force-only release.",
    },
    recovery_blank_ms: {
      summary: "Blank after release before a new touch can start.",
      raise: "Longer mute; fewer rebounds.",
      lower: "Faster re-arm.",
    },
    gap_release_ms: {
      summary: "Scan pause that forces release into recovery.",
      raise: "Tolerates longer stalls.",
      lower: "Short gaps force release sooner.",
    },
    motion_threshold: {
      summary: "Trackball |dx|+|dy| that marks motion as recent.",
      raise: "Needs bigger ball moves to count as motion.",
      lower: "Tiny ball noise can count as motion assist.",
    },
    motion_touch_delta: {
      summary: "Onset residual used while motion is recent (usually lower than touch_delta).",
      raise: "Motion-assisted onset still needs more force.",
      lower: "Light force + motion latches sooner.",
    },
    motion_hold_ms: {
      summary: "How long a motion spike keeps the “recent motion” flag.",
      raise: "Motion assist lasts longer after a flick.",
      lower: "Assist window closes quickly.",
    },
    motion_release_ms: {
      summary: "Extra release confirm time added while motion is recent.",
      raise: "Harder to release while rolling the ball.",
      lower: "Less hold-through-motion; easier off while moving.",
    },
  },

  atlas_phase_v1: {
    frontend: {
      summary: "Prefilter before the phase detector: raw, causal mean/median, slew-limited, or exponential.",
      raise: "Higher enum → smoother / slower front ends (see dropdown).",
      lower: "Lower enum → closer to raw (noisier, lower latency).",
    },
    frontend_param: {
      summary: "Front-end tuning: odd window for mean/median, max ADC/ms for slew, tau ms for exponential.",
      raise: "More smoothing or slower slew / longer EWMA tau.",
      lower: "Less smoothing or faster tracking.",
    },
    cadence_ms: {
      summary: "How often the phase detector evaluates (1–20 ms).",
      raise: "Runs less often; lower CPU, coarser timing.",
      lower: "Evaluates more often; snappier, more work.",
    },
    gap_ms: {
      summary: "Sample pause that resets detector state as a scan gap.",
      raise: "Tolerates longer stalls before reset.",
      lower: "Short stalls clear state sooner.",
    },
    motion_mode: {
      summary: "Bit flags: bit0 assists idle→touch, bit1 holds/relatches while touched (0–3).",
      raise: "Enables more motion assist paths.",
      lower: "Toward force-only decisions.",
    },
    motion_window_ms: {
      summary: "How long after ball motion it still counts as recent.",
      raise: "Motion assist lasts longer.",
      lower: "Assist expires sooner.",
    },
    motion_force_floor: {
      summary: "Minimum residual force required for motion-assisted early latch / hold.",
      raise: "Motion alone is not enough; needs more force.",
      lower: "Light force + motion can latch.",
    },
    motion_threshold: {
      summary: "Trackball magnitude that refreshes last-motion time.",
      raise: "Needs bigger moves to count.",
      lower: "Tiny moves refresh motion.",
    },
    baseline_tau_ms: {
      summary: "EWMA time constant for the unloaded baseline (frozen while touched).",
      raise: "Baseline adapts slowly; ignores slow drift less aggressively.",
      lower: "Baseline tracks idle faster; can absorb slow presses.",
    },
    excursion_ms: {
      summary: "Causal window used for recent floor/peak excursion measures.",
      raise: "Looks further back; slower rise/fall features.",
      lower: "Shorter memory; reacts to recent extremes only.",
    },
    onset_rise: {
      summary: "Rise from the recent floor that can start touch (with residual path).",
      raise: "Needs a sharper upward excursion.",
      lower: "Smaller rises can onset.",
    },
    release_fall: {
      summary: "Fall from the recent peak that can start release.",
      raise: "Needs a deeper downward excursion.",
      lower: "Smaller falls can release.",
    },
    onset_residual: {
      summary: "Force above unloaded center that can start touch.",
      raise: "Harder force-only onset.",
      lower: "Easier force-only onset.",
    },
    release_residual: {
      summary: "Force relative to unloaded center for the release residual path.",
      raise: "Must fall further toward baseline to release.",
      lower: "Release residual is easier to meet.",
    },
    onset_dwell_ms: {
      summary: "How long onset conditions must hold before touch (motion assist can halve this).",
      raise: "Longer on debounce.",
      lower: "Faster on latch.",
    },
    release_dwell_ms: {
      summary: "How long release conditions must hold before off.",
      raise: "Longer off debounce.",
      lower: "Faster lift detection.",
    },
    retouch_rise: {
      summary: "Post-release rise (with motion + force floor) that can relatch early after quarantine.",
      raise: "Needs a stronger rebound/retouch rise.",
      lower: "Easier early relatch after lift.",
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
