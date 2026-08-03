// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "fsr_detector.h"

#include <limits.h>
#include <stddef.h>

#define FSR_Q8_ONE 256L

static uint32_t fsr_elapsed(uint32_t now, uint32_t then) {
    return now - then;
}

static int16_t fsr_clamp_adc(int32_t value) {
    if (value < 0) {
        return 0;
    }
    if (value > 4095) {
        return 4095;
    }
    return (int16_t)value;
}

static int32_t fsr_abs32(int32_t value) {
    return value < 0 ? -value : value;
}

static int32_t fsr_max32(int32_t left, int32_t right) {
    return left > right ? left : right;
}

static int32_t fsr_clamp32(int32_t value, int32_t minimum, int32_t maximum) {
    if (value < minimum) {
        return minimum;
    }
    if (value > maximum) {
        return maximum;
    }
    return value;
}

static int16_t fsr_q8_to_adc(int32_t value) {
    return fsr_clamp_adc((value + (FSR_Q8_ONE / 2)) / FSR_Q8_ONE);
}

static int16_t fsr_median_values(int16_t *values, uint8_t count) {
    for (uint8_t i = 1; i < count; i++) {
        int16_t value = values[i];
        uint8_t j     = i;
        while (j > 0 && values[j - 1] > value) {
            values[j] = values[j - 1];
            j--;
        }
        values[j] = value;
    }

    uint8_t middle = count / 2;
    if ((count % 2) != 0) {
        return values[middle];
    }
    return (int16_t)(((int32_t)values[middle - 1] + values[middle]) / 2);
}

static int16_t fsr_filter_reading(fsr_detector_t *detector, int16_t reading) {
    detector->raw_samples[detector->raw_sample_index] = reading;
    detector->raw_sample_index = (detector->raw_sample_index + 1) % 3;
    if (detector->raw_sample_count < 3) {
        detector->raw_sample_count++;
    }

    int16_t samples[3];
    for (uint8_t i = 0; i < detector->raw_sample_count; i++) {
        samples[i] = detector->raw_samples[i];
    }
    return fsr_median_values(samples, detector->raw_sample_count);
}

static int16_t fsr_baseline(const fsr_detector_t *detector) {
    return fsr_q8_to_adc(detector->baseline_q8);
}

static int16_t fsr_touch_trigger(const fsr_detector_t *detector) {
    return fsr_clamp_adc((int32_t)fsr_baseline(detector) +
                         detector->config.touch_threshold);
}

static int16_t fsr_release_floor(const fsr_detector_t *detector) {
    return fsr_clamp_adc((int32_t)fsr_touch_trigger(detector) -
                         detector->config.release_threshold +
                         detector->config.release_margin);
}

static void fsr_reset_candidates(fsr_detector_t *detector) {
    detector->candidate_pending             = false;
    detector->touch_score                   = 0;
    detector->retouch_pending               = false;
    detector->retouch_score                 = 0;
    detector->provisional_score             = 0;
    detector->provisional_cancel_pending    = false;
}

static void fsr_set_state(fsr_detector_t *detector,
                          fsr_detector_state_t state,
                          bool touched,
                          uint32_t now_ms) {
    detector->state            = state;
    detector->touched          = touched;
    detector->state_started_ms = now_ms;
    detector->candidate_pending = false;
}

static void fsr_recovery_clear(fsr_detector_t *detector) {
    detector->recovery_head           = 0;
    detector->recovery_count          = 0;
    detector->last_recovery_sample_ms = 0;
    detector->last_recovery_check_ms  = 0;
}

static void fsr_recovery_add(fsr_detector_t *detector,
                             uint32_t now_ms,
                             int16_t reading,
                             bool force) {
    if (!force && detector->recovery_count > 0 &&
        fsr_elapsed(now_ms, detector->last_recovery_sample_ms) <
            detector->config.recovery_sample_interval_ms) {
        return;
    }

    detector->recovery_times[detector->recovery_head]  = now_ms;
    detector->recovery_values[detector->recovery_head] = reading;
    detector->recovery_head =
        (detector->recovery_head + 1) % FSR_DETECTOR_RECOVERY_CAPACITY;
    if (detector->recovery_count < FSR_DETECTOR_RECOVERY_CAPACITY) {
        detector->recovery_count++;
    }
    detector->last_recovery_sample_ms = now_ms;
}

static uint8_t fsr_recovery_index(const fsr_detector_t *detector,
                                  uint8_t logical_index) {
    uint16_t oldest =
        (uint16_t)detector->recovery_head + FSR_DETECTOR_RECOVERY_CAPACITY -
        detector->recovery_count;
    return (uint8_t)((oldest + logical_index) %
                     FSR_DETECTOR_RECOVERY_CAPACITY);
}

static int16_t fsr_recovery_predict(const fsr_detector_t *detector,
                                    uint32_t now_ms,
                                    int16_t fallback,
                                    int16_t *slope_out) {
    if (detector->recovery_count == 0) {
        *slope_out = 0;
        return fallback;
    }

    uint8_t first_logical = 0;
    for (uint8_t i = 0; i < detector->recovery_count; i++) {
        uint8_t index = fsr_recovery_index(detector, i);
        if (fsr_elapsed(now_ms, detector->recovery_times[index]) <=
            detector->config.recovery_prediction_window_ms) {
            first_logical = i;
            break;
        }
        first_logical = i;
    }

    uint8_t first_index = fsr_recovery_index(detector, first_logical);
    uint8_t last_index =
        fsr_recovery_index(detector, detector->recovery_count - 1);
    uint32_t first_time = detector->recovery_times[first_index];
    uint32_t last_time  = detector->recovery_times[last_index];
    int32_t slope       = 0;
    uint32_t duration   = fsr_elapsed(last_time, first_time);
    if (duration > 0) {
        slope = ((int32_t)detector->recovery_values[last_index] -
                 detector->recovery_values[first_index]) *
                1000L / (int32_t)duration;
        slope = fsr_clamp32(slope,
                            -(int32_t)detector->config.recovery_max_slope,
                            detector->config.recovery_max_slope);
    }

    *slope_out = (int16_t)slope;
    int32_t prediction = detector->recovery_values[last_index] +
                         slope * (int32_t)fsr_elapsed(now_ms, last_time) / 1000L;
    return fsr_clamp_adc(prediction);
}

static bool fsr_recovery_is_quiet(fsr_detector_t *detector,
                                  uint32_t now_ms,
                                  int16_t *median_out) {
    if (detector->recovery_count < 3) {
        return false;
    }

    int16_t values[FSR_DETECTOR_RECOVERY_CAPACITY];
    uint32_t first_time = 0;
    uint32_t last_time  = 0;
    uint8_t count       = 0;
    int16_t minimum     = 4095;
    int16_t maximum     = 0;

    for (uint8_t i = 0; i < detector->recovery_count; i++) {
        uint8_t index = fsr_recovery_index(detector, i);
        if (fsr_elapsed(now_ms, detector->recovery_times[index]) >
            detector->config.recovery_quiet_window_ms) {
            continue;
        }
        int16_t value = detector->recovery_values[index];
        if (count == 0) {
            first_time = detector->recovery_times[index];
        }
        last_time       = detector->recovery_times[index];
        values[count++] = value;
        if (value < minimum) {
            minimum = value;
        }
        if (value > maximum) {
            maximum = value;
        }
    }

    uint8_t minimum_count = detector->config.recovery_quiet_window_ms / 25;
    if (minimum_count < 3) {
        minimum_count = 3;
    }
    if (count < minimum_count ||
        maximum - minimum > detector->config.recovery_quiet_range) {
        return false;
    }

    uint32_t duration = fsr_elapsed(last_time, first_time);
    int32_t slope = duration > 0
                        ? fsr_abs32(((int32_t)values[count - 1] - values[0]) *
                                    1000L / (int32_t)duration)
                        : 0;
    if (slope > detector->config.recovery_quiet_slope) {
        return false;
    }

    *median_out = fsr_median_values(values, count);
    return true;
}

static void fsr_enter_recovery(fsr_detector_t *detector,
                               int16_t reading,
                               uint32_t now_ms,
                               bool preserve_history) {
    fsr_set_state(detector, FSR_DETECTOR_RECOVERY, false, now_ms);
    detector->recovery_started_ms = now_ms;
    detector->retouch_pending     = false;
    detector->retouch_score       = 0;
    if (!preserve_history) {
        fsr_recovery_clear(detector);
    }
    fsr_recovery_add(detector, now_ms, reading, true);
}

static fsr_detector_output_t fsr_make_output(const fsr_detector_t *detector,
                                             fsr_detector_state_t old_state,
                                             bool old_touched,
                                             fsr_detector_reason_t reason) {
    fsr_detector_output_t output = fsr_detector_output(detector);
    output.state_changed   = detector->state != old_state;
    output.touched_changed = detector->touched != old_touched;
    output.reason          = reason;
    return output;
}

void fsr_detector_init(fsr_detector_t *detector,
                       const fsr_detector_config_t *config) {
    *detector        = (fsr_detector_t){0};
    detector->config = *config;
    detector->state  = FSR_DETECTOR_IDLE;
}

void fsr_detector_set_touch_threshold(fsr_detector_t *detector,
                                      uint16_t threshold) {
    detector->config.touch_threshold = threshold;
}

fsr_detector_output_t fsr_detector_calibrate(fsr_detector_t *detector,
                                             int16_t reading,
                                             uint32_t now_ms) {
    fsr_detector_state_t old_state = detector->state;
    bool old_touched               = detector->touched;
    fsr_detector_config_t config   = detector->config;
    fsr_detector_init(detector, &config);
    detector->initialized       = true;
    detector->last_step_ms      = now_ms;
    detector->baseline_q8       = (int32_t)reading * FSR_Q8_ONE;
    detector->previous_filtered = reading;
    detector->filtered          = reading;
    detector->release_level     = fsr_release_floor(detector);
    detector->recovery_prediction = reading;
    detector->raw_sample_count  = 3;
    detector->raw_sample_index  = 0;
    for (uint8_t i = 0; i < 3; i++) {
        detector->raw_samples[i] = reading;
    }
    return fsr_make_output(detector, old_state, old_touched,
                           FSR_DETECTOR_REASON_CALIBRATED);
}

fsr_detector_output_t fsr_detector_step(fsr_detector_t *detector,
                                        int16_t reading,
                                        uint32_t now_ms,
                                        bool motion_recent) {
    if (!detector->initialized) {
        return fsr_detector_calibrate(detector, reading, now_ms);
    }

    fsr_detector_state_t old_state = detector->state;
    bool old_touched               = detector->touched;
    fsr_detector_reason_t reason   = FSR_DETECTOR_REASON_NONE;
    uint32_t elapsed = fsr_elapsed(now_ms, detector->last_step_ms);
    uint16_t dt      = elapsed == 0 ? 1 : (elapsed > 80 ? 80 : elapsed);
    uint32_t rate_dt = elapsed == 0 ? 1 : elapsed;
    detector->last_step_ms = now_ms;

    int16_t filtered     = fsr_filter_reading(detector, reading);
    int16_t baseline     = fsr_baseline(detector);
    int32_t delta        = (int32_t)filtered - baseline;
    int32_t rise_rate    = ((int32_t)filtered - detector->previous_filtered) *
                           1000L / (int32_t)rate_dt;
    detector->filtered   = filtered;
    detector->release_level = fsr_release_floor(detector);
    detector->recovery_prediction = baseline;

    if (detector->state == FSR_DETECTOR_IDLE) {
        if (delta <= -(int32_t)detector->config.shock_delta) {
            fsr_enter_recovery(detector, filtered, now_ms, false);
            reason = FSR_DETECTOR_REASON_IDLE_SHOCK;
        } else {
            if (delta >= detector->config.touch_threshold) {
                if (!detector->candidate_pending) {
                    detector->candidate_pending    = true;
                    detector->candidate_started_ms = now_ms;
                }
            } else {
                detector->candidate_pending = false;
            }

            int32_t touch_evidence =
                fsr_max32(0, delta - detector->config.slow_touch_guard);
            if (touch_evidence > 0) {
                detector->touch_score += touch_evidence * dt;
            } else {
                detector->touch_score -=
                    (int32_t)detector->config.slow_touch_leak_per_ms * dt;
                if (detector->touch_score < 0) {
                    detector->touch_score = 0;
                }
            }

            bool fast = detector->candidate_pending &&
                        fsr_elapsed(now_ms, detector->candidate_started_ms) + dt >=
                            detector->config.touch_fast_duration_ms;
            bool slow = detector->touch_score >=
                        (int32_t)detector->config.slow_touch_area;
            if (fast) {
                fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
                detector->touch_peak_q8 = (int32_t)filtered * FSR_Q8_ONE;
                fsr_reset_candidates(detector);
                reason = FSR_DETECTOR_REASON_TOUCH_FAST;
            } else if (slow) {
                fsr_set_state(detector, FSR_DETECTOR_PROVISIONAL_TOUCH, true,
                              now_ms);
                detector->provisional_started_ms = now_ms;
                detector->provisional_prediction = baseline;
                detector->provisional_slope      = 0;
                detector->provisional_score      = 0;
                detector->provisional_cancel_pending = false;
                reason = FSR_DETECTOR_REASON_TOUCH_SLOW_PROVISIONAL;
            } else if (delta < detector->config.slow_touch_guard &&
                       fsr_abs32(delta) <= detector->config.baseline_gate) {
                int32_t difference_q8 =
                    (int32_t)filtered * FSR_Q8_ONE - detector->baseline_q8;
                int32_t step_q8 = difference_q8 *
                                  detector->config.baseline_alpha_per_mille /
                                  1000L;
                int32_t maximum_up =
                    (int32_t)detector->config.baseline_up_rate * dt *
                    FSR_Q8_ONE / 1000L;
                int32_t maximum_down =
                    (int32_t)detector->config.baseline_down_rate * dt *
                    FSR_Q8_ONE / 1000L;
                detector->baseline_q8 +=
                    fsr_clamp32(step_q8, -maximum_down, maximum_up);
            }
        }
    } else if (detector->state == FSR_DETECTOR_TOUCHED ||
               detector->state == FSR_DETECTOR_RELEASING) {
        int32_t peak_decay =
            (int32_t)detector->config.touch_peak_decay_rate * dt *
            FSR_Q8_ONE / 1000L;
        detector->touch_peak_q8 = fsr_max32(
            (int32_t)filtered * FSR_Q8_ONE,
            detector->touch_peak_q8 - peak_decay);
        int16_t release_level = fsr_clamp_adc(fsr_max32(
            fsr_release_floor(detector),
            fsr_q8_to_adc(detector->touch_peak_q8) -
                detector->config.release_drop));
        detector->release_level = release_level;
        bool low = filtered <= release_level;
        bool protected_by_motion =
            motion_recent &&
            filtered >= baseline + detector->config.release_motion_min_excess;

        if (detector->state == FSR_DETECTOR_TOUCHED) {
            if (low && !protected_by_motion) {
                fsr_set_state(detector, FSR_DETECTOR_RELEASING, true, now_ms);
                reason = FSR_DETECTOR_REASON_RELEASE_STARTED;
            }
        } else if (!low || protected_by_motion) {
            fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
            reason = FSR_DETECTOR_REASON_RELEASE_REJECTED;
        } else if (fsr_elapsed(now_ms, detector->state_started_ms) + dt >=
                   detector->config.release_confirm_ms) {
            fsr_enter_recovery(detector, filtered, now_ms, false);
            reason = FSR_DETECTOR_REASON_RELEASE_CONFIRMED;
        }
    } else if (detector->state == FSR_DETECTOR_RECOVERY) {
        uint32_t recovery_age =
            fsr_elapsed(now_ms, detector->recovery_started_ms);
        int16_t prediction_slope = 0;
        int16_t prediction = fsr_recovery_predict(
            detector, now_ms, detector->previous_filtered, &prediction_slope);
        detector->recovery_prediction = prediction;
        int32_t excess                = (int32_t)filtered - prediction;
        int32_t anchor_excess         = (int32_t)filtered - baseline;

        bool start_assist =
            recovery_age >= detector->config.recovery_min_ms && motion_recent &&
            (excess >= detector->config.retouch_start_excess ||
             anchor_excess >= detector->config.retouch_anchor_start);
        if (start_assist && !detector->retouch_pending) {
            detector->retouch_pending    = true;
            detector->retouch_started_ms = now_ms;
            detector->retouch_score      = 0;
        }

        if (detector->retouch_pending) {
            int32_t evidence = fsr_max32(
                0, fsr_max32(excess - detector->config.retouch_slow_guard,
                             anchor_excess -
                                 detector->config.retouch_anchor_min));
            detector->retouch_score +=
                (evidence - detector->config.retouch_leak_per_ms) * dt;
            if (detector->retouch_score < 0) {
                detector->retouch_score = 0;
            }
            if (fsr_elapsed(now_ms, detector->retouch_started_ms) >
                    detector->config.retouch_pending_timeout_ms &&
                detector->retouch_score <
                    (int32_t)detector->config.retouch_area) {
                detector->retouch_pending = false;
                detector->retouch_score   = 0;
            }
        }

        bool strong =
            recovery_age >= detector->config.recovery_min_ms &&
            excess >= detector->config.retouch_fast_excess &&
            (rise_rate >= detector->config.retouch_fast_rise_rate ||
             motion_recent);
        if (strong) {
            if (!detector->candidate_pending) {
                detector->candidate_pending    = true;
                detector->candidate_started_ms = now_ms;
            }
        } else {
            detector->candidate_pending = false;
        }

        bool fast = detector->candidate_pending &&
                    fsr_elapsed(now_ms, detector->candidate_started_ms) + dt >=
                        detector->config.retouch_confirm_ms;
        bool slow = detector->retouch_pending &&
                    detector->retouch_score >=
                        (int32_t)detector->config.retouch_area;
        if (fast) {
            fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
            detector->touch_peak_q8 = (int32_t)filtered * FSR_Q8_ONE;
            fsr_recovery_clear(detector);
            fsr_reset_candidates(detector);
            reason = FSR_DETECTOR_REASON_RETOUCH_FAST;
        } else if (slow) {
            fsr_set_state(detector, FSR_DETECTOR_PROVISIONAL_TOUCH, true,
                          now_ms);
            detector->provisional_started_ms = now_ms;
            detector->provisional_prediction = prediction;
            detector->provisional_slope      = prediction_slope;
            detector->provisional_score      = 0;
            detector->provisional_cancel_pending = false;
            detector->retouch_pending = false;
            detector->retouch_score   = 0;
            reason = FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL;
        } else {
            if (!detector->retouch_pending &&
                excess <= detector->config.recovery_track_gate) {
                fsr_recovery_add(detector, now_ms, filtered, false);
            }

            if (recovery_age >= detector->config.recovery_rearm_min_ms &&
                (detector->last_recovery_check_ms == 0 ||
                 fsr_elapsed(now_ms, detector->last_recovery_check_ms) >= 20)) {
                detector->last_recovery_check_ms = now_ms;
                int16_t recovered_baseline       = 0;
                if (fsr_recovery_is_quiet(detector, now_ms,
                                          &recovered_baseline)) {
                    detector->baseline_q8 =
                        (int32_t)recovered_baseline * FSR_Q8_ONE;
                    fsr_set_state(detector, FSR_DETECTOR_IDLE, false, now_ms);
                    fsr_recovery_clear(detector);
                    fsr_reset_candidates(detector);
                    reason = FSR_DETECTOR_REASON_RECOVERY_COMPLETE;
                }
            }
        }
    } else {
        uint32_t provisional_age =
            fsr_elapsed(now_ms, detector->provisional_started_ms);
        int16_t prediction = fsr_clamp_adc(
            (int32_t)detector->provisional_prediction +
            (int32_t)detector->provisional_slope * provisional_age / 1000L);
        detector->recovery_prediction = prediction;
        int32_t excess                = (int32_t)filtered - prediction;
        int32_t evidence = fsr_max32(
            0, excess - detector->config.provisional_guard);
        detector->provisional_score +=
            (evidence - detector->config.provisional_leak_per_ms) * dt;
        if (detector->provisional_score < 0) {
            detector->provisional_score = 0;
        }

        if (excess >= detector->config.provisional_strong_excess ||
            detector->provisional_score >=
                (int32_t)detector->config.provisional_area) {
            fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
            detector->touch_peak_q8 = (int32_t)filtered * FSR_Q8_ONE;
            detector->candidate_pending = false;
            reason = FSR_DETECTOR_REASON_PROVISIONAL_CONFIRMED;
        } else {
            bool cancel =
                excess <= detector->config.provisional_cancel_excess &&
                !motion_recent;
            if (cancel) {
                if (!detector->provisional_cancel_pending) {
                    detector->provisional_cancel_pending    = true;
                    detector->provisional_cancel_started_ms = now_ms;
                }
            } else {
                detector->provisional_cancel_pending = false;
            }

            bool canceled =
                detector->provisional_cancel_pending &&
                fsr_elapsed(now_ms,
                            detector->provisional_cancel_started_ms) +
                        dt >=
                    detector->config.provisional_cancel_ms;
            bool timed_out =
                provisional_age >= detector->config.provisional_timeout_ms;
            if (canceled || timed_out) {
                fsr_enter_recovery(detector, filtered, now_ms, true);
                reason = FSR_DETECTOR_REASON_PROVISIONAL_REJECTED;
            }
        }
    }

    detector->previous_filtered = filtered;
    return fsr_make_output(detector, old_state, old_touched, reason);
}

fsr_detector_output_t fsr_detector_output(const fsr_detector_t *detector) {
    return (fsr_detector_output_t){
        .filtered            = detector->filtered,
        .baseline            = fsr_baseline(detector),
        .touch_trigger       = fsr_touch_trigger(detector),
        .release_level       = detector->release_level,
        .recovery_prediction = detector->recovery_prediction,
        .touched             = detector->touched,
        .state               = detector->state,
        .reason              = FSR_DETECTOR_REASON_NONE,
    };
}

const char *fsr_detector_state_name(fsr_detector_state_t state) {
    switch (state) {
        case FSR_DETECTOR_IDLE:
            return "idle";
        case FSR_DETECTOR_TOUCHED:
            return "touched";
        case FSR_DETECTOR_RELEASING:
            return "releasing";
        case FSR_DETECTOR_RECOVERY:
            return "recovery";
        case FSR_DETECTOR_PROVISIONAL_TOUCH:
            return "provisional";
    }
    return "unknown";
}

const char *fsr_detector_reason_name(fsr_detector_reason_t reason) {
    switch (reason) {
        case FSR_DETECTOR_REASON_NONE:
            return "none";
        case FSR_DETECTOR_REASON_CALIBRATED:
            return "calibrated";
        case FSR_DETECTOR_REASON_IDLE_SHOCK:
            return "idle_shock";
        case FSR_DETECTOR_REASON_TOUCH_FAST:
            return "touch_fast";
        case FSR_DETECTOR_REASON_TOUCH_SLOW_PROVISIONAL:
            return "touch_slow_provisional";
        case FSR_DETECTOR_REASON_RELEASE_STARTED:
            return "release_started";
        case FSR_DETECTOR_REASON_RELEASE_REJECTED:
            return "release_rejected";
        case FSR_DETECTOR_REASON_RELEASE_CONFIRMED:
            return "release_confirmed";
        case FSR_DETECTOR_REASON_RETOUCH_FAST:
            return "retouch_fast";
        case FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL:
            return "retouch_provisional";
        case FSR_DETECTOR_REASON_PROVISIONAL_CONFIRMED:
            return "provisional_confirmed";
        case FSR_DETECTOR_REASON_PROVISIONAL_REJECTED:
            return "provisional_rejected";
        case FSR_DETECTOR_REASON_RECOVERY_COMPLETE:
            return "recovery_complete";
    }
    return "unknown";
}
