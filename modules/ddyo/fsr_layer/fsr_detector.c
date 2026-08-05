// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "fsr_detector.h"

#include <stddef.h>

typedef struct {
    int16_t minimum;
    int16_t maximum;
    bool valid;
} fsr_window_t;

static uint32_t fsr_elapsed(uint32_t now, uint32_t then) {
    return now - then;
}

static int16_t fsr_median(int16_t *values, uint8_t count) {
    for (uint8_t i = 1; i < count; i++) {
        int16_t value = values[i];
        uint8_t j     = i;
        while (j > 0 && values[j - 1] > value) {
            values[j] = values[j - 1];
            j--;
        }
        values[j] = value;
    }
    return values[count / 2];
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
    return fsr_median(samples, detector->raw_sample_count);
}

static uint8_t fsr_history_index(const fsr_detector_t *detector,
                                 uint8_t logical_index) {
    uint16_t oldest =
        (uint16_t)detector->history_head + FSR_DETECTOR_HISTORY_CAPACITY -
        detector->history_count;
    return (uint8_t)((oldest + logical_index) %
                     FSR_DETECTOR_HISTORY_CAPACITY);
}

static void fsr_history_add(fsr_detector_t *detector,
                            uint32_t now_ms,
                            int16_t reading) {
    detector->history_times[detector->history_head]  = now_ms;
    detector->history_values[detector->history_head] = reading;
    detector->history_head =
        (detector->history_head + 1) % FSR_DETECTOR_HISTORY_CAPACITY;
    if (detector->history_count < FSR_DETECTOR_HISTORY_CAPACITY) {
        detector->history_count++;
    }
}

static fsr_window_t fsr_previous_window(const fsr_detector_t *detector,
                                        uint32_t now_ms,
                                        uint16_t window_ms) {
    fsr_window_t window = {0};
    for (uint8_t i = 0; i < detector->history_count; i++) {
        uint8_t index = fsr_history_index(detector, i);
        if (fsr_elapsed(now_ms, detector->history_times[index]) > window_ms) {
            continue;
        }
        int16_t value = detector->history_values[index];
        if (!window.valid || value < window.minimum) {
            window.minimum = value;
        }
        if (!window.valid || value > window.maximum) {
            window.maximum = value;
        }
        window.valid = true;
    }
    return window;
}

static bool fsr_recent_range(const fsr_detector_t *detector,
                             uint32_t now_ms,
                             uint16_t window_ms,
                             int16_t *range_out) {
    bool valid          = false;
    uint32_t oldest_age = 0;
    int16_t minimum     = 0;
    int16_t maximum     = 0;
    uint8_t count       = 0;

    for (uint8_t i = 0; i < detector->history_count; i++) {
        uint8_t index = fsr_history_index(detector, i);
        uint32_t age  = fsr_elapsed(now_ms, detector->history_times[index]);
        if (age > window_ms) {
            continue;
        }
        int16_t value = detector->history_values[index];
        if (!valid || value < minimum) {
            minimum = value;
        }
        if (!valid || value > maximum) {
            maximum = value;
        }
        if (!valid || age > oldest_age) {
            oldest_age = age;
        }
        valid = true;
        count++;
    }

    if (!valid || count < 3 || oldest_age + 1 < window_ms) {
        return false;
    }
    *range_out = maximum - minimum;
    return true;
}

static void fsr_set_state(fsr_detector_t *detector,
                          fsr_detector_state_t state,
                          bool touched,
                          uint32_t now_ms) {
    detector->state             = state;
    detector->touched           = touched;
    detector->state_started_ms  = now_ms;
    detector->validation_pending = false;
}

static void fsr_begin_provisional(fsr_detector_t *detector,
                                  int16_t anchor,
                                  int16_t reading,
                                  uint32_t now_ms) {
    detector->touch_anchor = anchor;
    fsr_set_state(detector, FSR_DETECTOR_PROVISIONAL_TOUCH, false, now_ms);
    if (reading >= anchor + detector->config.touch_hold_delta) {
        detector->validation_pending    = true;
        detector->validation_started_ms = now_ms;
    }
}

static void fsr_enter_recovery(fsr_detector_t *detector,
                               int16_t anchor,
                               uint32_t now_ms) {
    detector->recovery_anchor = anchor;
    fsr_set_state(detector, FSR_DETECTOR_RECOVERY, false, now_ms);
}

static int16_t fsr_output_anchor(const fsr_detector_t *detector) {
    switch (detector->state) {
        case FSR_DETECTOR_PROVISIONAL_TOUCH:
        case FSR_DETECTOR_TOUCHED:
            return detector->touch_anchor;
        case FSR_DETECTOR_RELEASE_PENDING:
            return detector->release_anchor;
        case FSR_DETECTOR_RECOVERY:
            return detector->recovery_anchor;
        case FSR_DETECTOR_IDLE:
            return detector->filtered;
    }
    return detector->filtered;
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

void fsr_detector_set_touch_jump(fsr_detector_t *detector,
                                 uint16_t touch_jump) {
    detector->config.touch_jump = touch_jump;
}

fsr_detector_output_t fsr_detector_reset(fsr_detector_t *detector,
                                         int16_t reading,
                                         uint32_t now_ms) {
    fsr_detector_state_t old_state = detector->state;
    bool old_touched               = detector->touched;
    fsr_detector_config_t config   = detector->config;
    fsr_detector_init(detector, &config);

    detector->initialized      = true;
    detector->filtered         = reading;
    detector->touch_anchor     = reading;
    detector->release_anchor   = reading;
    detector->release_level    = reading;
    detector->recovery_anchor  = reading;
    detector->raw_sample_count = 3;
    for (uint8_t i = 0; i < 3; i++) {
        detector->raw_samples[i] = reading;
    }
    fsr_history_add(detector, now_ms, reading);
    return fsr_make_output(detector, old_state, old_touched,
                           FSR_DETECTOR_REASON_RESET);
}

fsr_detector_output_t fsr_detector_step(fsr_detector_t *detector,
                                        int16_t reading,
                                        uint32_t now_ms,
                                        bool motion_recent) {
    if (!detector->initialized) {
        return fsr_detector_reset(detector, reading, now_ms);
    }

    fsr_detector_state_t old_state = detector->state;
    bool old_touched               = detector->touched;
    fsr_detector_reason_t reason   = FSR_DETECTOR_REASON_NONE;
    int16_t filtered               = fsr_filter_reading(detector, reading);
    fsr_window_t touch_window = fsr_previous_window(
        detector, now_ms, detector->config.touch_jump_window_ms);
    fsr_window_t release_window = fsr_previous_window(
        detector, now_ms, detector->config.release_drop_window_ms);

    detector->filtered = filtered;
    detector->rise = touch_window.valid ? filtered - touch_window.minimum : 0;
    detector->drop =
        release_window.valid ? release_window.maximum - filtered : 0;
    fsr_history_add(detector, now_ms, filtered);

    int16_t quiet_range = 0;
    bool quiet_window_ready = fsr_recent_range(
        detector, now_ms, detector->config.recovery_quiet_window_ms,
        &quiet_range);
    detector->quiet_range = quiet_window_ready ? quiet_range : 0;

    if (detector->state == FSR_DETECTOR_IDLE) {
        if (detector->drop >= detector->config.idle_shock_drop) {
            int16_t anchor = release_window.valid ? release_window.maximum
                                                  : filtered;
            fsr_enter_recovery(detector, anchor, now_ms);
            reason = FSR_DETECTOR_REASON_IDLE_SHOCK;
        } else if (detector->rise >= detector->config.touch_jump) {
            int16_t anchor = touch_window.valid ? touch_window.minimum
                                                : filtered;
            fsr_begin_provisional(detector, anchor, filtered, now_ms);
            reason = FSR_DETECTOR_REASON_TOUCH_PROVISIONAL;
        }
    } else if (detector->state == FSR_DETECTOR_PROVISIONAL_TOUCH) {
        if (detector->drop >= detector->config.idle_shock_drop) {
            fsr_enter_recovery(detector, detector->touch_anchor, now_ms);
            reason = FSR_DETECTOR_REASON_PROVISIONAL_REJECTED;
        } else {
            bool held = filtered >=
                        detector->touch_anchor +
                            detector->config.touch_hold_delta;
            if (held && !detector->validation_pending) {
                detector->validation_pending    = true;
                detector->validation_started_ms = now_ms;
            } else if (!held) {
                detector->validation_pending = false;
            }

            if (detector->validation_pending &&
                fsr_elapsed(now_ms, detector->validation_started_ms) >=
                    detector->config.touch_validate_ms) {
                fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
                reason = FSR_DETECTOR_REASON_TOUCH_CONFIRMED;
            } else if (fsr_elapsed(now_ms, detector->state_started_ms) >=
                       detector->config.provisional_timeout_ms) {
                fsr_enter_recovery(detector, detector->touch_anchor, now_ms);
                reason = FSR_DETECTOR_REASON_PROVISIONAL_REJECTED;
            }
        }
    } else if (detector->state == FSR_DETECTOR_TOUCHED) {
        if (detector->drop >= detector->config.release_drop) {
            detector->release_anchor =
                release_window.valid ? release_window.maximum : filtered;
            detector->release_level = filtered;
            fsr_set_state(detector, FSR_DETECTOR_RELEASE_PENDING, true,
                          now_ms);
            reason = FSR_DETECTOR_REASON_RELEASE_PENDING;
        }
    } else if (detector->state == FSR_DETECTOR_RELEASE_PENDING) {
        if (filtered < detector->release_level) {
            detector->release_level = filtered;
        }

        int16_t rebound_level =
            detector->release_anchor - detector->config.touch_hold_delta;
        if (filtered >= rebound_level) {
            fsr_set_state(detector, FSR_DETECTOR_TOUCHED, true, now_ms);
            reason = FSR_DETECTOR_REASON_RELEASE_REJECTED;
        } else if (fsr_elapsed(now_ms, detector->state_started_ms) >=
                   detector->config.release_confirm_ms) {
            fsr_enter_recovery(detector, detector->release_anchor, now_ms);
            reason = FSR_DETECTOR_REASON_RELEASE_CONFIRMED;
        }
    } else {
        if (motion_recent &&
            detector->rise >= detector->config.retouch_jump) {
            int16_t anchor = touch_window.valid ? touch_window.minimum
                                                : filtered;
            fsr_begin_provisional(detector, anchor, filtered, now_ms);
            reason = FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL;
        } else if (fsr_elapsed(now_ms, detector->state_started_ms) >=
                       detector->config.recovery_min_ms &&
                   quiet_window_ready &&
                   quiet_range <= detector->config.recovery_quiet_range) {
            fsr_set_state(detector, FSR_DETECTOR_IDLE, false, now_ms);
            detector->touch_anchor = filtered;
            reason = FSR_DETECTOR_REASON_RECOVERY_COMPLETE;
        }
    }

    return fsr_make_output(detector, old_state, old_touched, reason);
}

fsr_detector_output_t fsr_detector_output(const fsr_detector_t *detector) {
    return (fsr_detector_output_t){
        .filtered    = detector->filtered,
        .anchor      = fsr_output_anchor(detector),
        .rise        = detector->rise,
        .drop        = detector->drop,
        .quiet_range = detector->quiet_range,
        .touched     = detector->touched,
        .state       = detector->state,
        .reason      = FSR_DETECTOR_REASON_NONE,
    };
}

const char *fsr_detector_state_name(fsr_detector_state_t state) {
    switch (state) {
        case FSR_DETECTOR_IDLE:
            return "idle";
        case FSR_DETECTOR_PROVISIONAL_TOUCH:
            return "provisional";
        case FSR_DETECTOR_TOUCHED:
            return "touched";
        case FSR_DETECTOR_RELEASE_PENDING:
            return "release_pending";
        case FSR_DETECTOR_RECOVERY:
            return "recovery";
    }
    return "unknown";
}

const char *fsr_detector_reason_name(fsr_detector_reason_t reason) {
    switch (reason) {
        case FSR_DETECTOR_REASON_NONE:
            return "none";
        case FSR_DETECTOR_REASON_RESET:
            return "reset";
        case FSR_DETECTOR_REASON_IDLE_SHOCK:
            return "idle_shock";
        case FSR_DETECTOR_REASON_TOUCH_PROVISIONAL:
            return "touch_provisional";
        case FSR_DETECTOR_REASON_TOUCH_CONFIRMED:
            return "touch_confirmed";
        case FSR_DETECTOR_REASON_PROVISIONAL_REJECTED:
            return "provisional_rejected";
        case FSR_DETECTOR_REASON_RELEASE_PENDING:
            return "release_pending";
        case FSR_DETECTOR_REASON_RELEASE_REJECTED:
            return "release_rejected";
        case FSR_DETECTOR_REASON_RELEASE_CONFIRMED:
            return "release_confirmed";
        case FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL:
            return "retouch_provisional";
        case FSR_DETECTOR_REASON_RECOVERY_COMPLETE:
            return "recovery_complete";
    }
    return "unknown";
}
