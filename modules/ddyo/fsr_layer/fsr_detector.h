// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FSR_DETECTOR_RECOVERY_CAPACITY 128

typedef enum {
    FSR_DETECTOR_IDLE,
    FSR_DETECTOR_TOUCHED,
    FSR_DETECTOR_RELEASING,
    FSR_DETECTOR_RECOVERY,
    FSR_DETECTOR_PROVISIONAL_TOUCH,
} fsr_detector_state_t;

typedef enum {
    FSR_DETECTOR_REASON_NONE,
    FSR_DETECTOR_REASON_CALIBRATED,
    FSR_DETECTOR_REASON_IDLE_SHOCK,
    FSR_DETECTOR_REASON_TOUCH_FAST,
    FSR_DETECTOR_REASON_TOUCH_SLOW_PROVISIONAL,
    FSR_DETECTOR_REASON_RELEASE_STARTED,
    FSR_DETECTOR_REASON_RELEASE_REJECTED,
    FSR_DETECTOR_REASON_RELEASE_CONFIRMED,
    FSR_DETECTOR_REASON_RETOUCH_FAST,
    FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL,
    FSR_DETECTOR_REASON_PROVISIONAL_CONFIRMED,
    FSR_DETECTOR_REASON_PROVISIONAL_REJECTED,
    FSR_DETECTOR_REASON_RECOVERY_COMPLETE,
} fsr_detector_reason_t;

typedef struct {
    uint16_t touch_threshold;
    uint16_t release_threshold;
    uint16_t shock_delta;
    uint16_t baseline_gate;
    uint16_t baseline_alpha_per_mille;
    uint16_t baseline_up_rate;
    uint16_t baseline_down_rate;
    uint16_t slow_touch_guard;
    uint32_t slow_touch_area;
    uint16_t slow_touch_leak_per_ms;
    uint16_t touch_fast_duration_ms;
    uint16_t touch_peak_decay_rate;
    uint16_t release_margin;
    uint16_t release_drop;
    uint16_t release_motion_min_excess;
    uint16_t release_confirm_ms;
    uint16_t recovery_min_ms;
    uint16_t recovery_prediction_window_ms;
    uint16_t recovery_max_slope;
    uint16_t recovery_track_gate;
    uint16_t recovery_sample_interval_ms;
    uint16_t recovery_rearm_min_ms;
    uint16_t recovery_quiet_window_ms;
    uint16_t recovery_quiet_range;
    uint16_t recovery_quiet_slope;
    uint16_t retouch_start_excess;
    uint16_t retouch_anchor_start;
    uint16_t retouch_anchor_min;
    uint16_t retouch_slow_guard;
    uint32_t retouch_area;
    uint16_t retouch_leak_per_ms;
    uint16_t retouch_pending_timeout_ms;
    uint16_t retouch_fast_excess;
    uint16_t retouch_fast_rise_rate;
    uint16_t retouch_confirm_ms;
    uint16_t provisional_guard;
    uint16_t provisional_strong_excess;
    uint32_t provisional_area;
    uint16_t provisional_leak_per_ms;
    uint16_t provisional_cancel_excess;
    uint16_t provisional_cancel_ms;
    uint16_t provisional_timeout_ms;
} fsr_detector_config_t;

typedef struct {
    int16_t  filtered;
    int16_t  baseline;
    int16_t  touch_trigger;
    int16_t  release_level;
    int16_t  recovery_prediction;
    bool     touched;
    bool     touched_changed;
    bool     state_changed;
    fsr_detector_state_t  state;
    fsr_detector_reason_t reason;
} fsr_detector_output_t;

typedef struct {
    fsr_detector_config_t config;
    fsr_detector_state_t  state;
    bool                  initialized;
    bool                  touched;

    uint32_t last_step_ms;
    uint32_t state_started_ms;
    uint32_t candidate_started_ms;
    bool     candidate_pending;

    int16_t raw_samples[3];
    uint8_t raw_sample_count;
    uint8_t raw_sample_index;
    int16_t previous_filtered;
    int16_t filtered;
    int16_t release_level;
    int16_t recovery_prediction;

    int32_t baseline_q8;
    int32_t touch_peak_q8;
    int32_t touch_score;

    uint32_t recovery_started_ms;
    uint32_t recovery_times[FSR_DETECTOR_RECOVERY_CAPACITY];
    int16_t  recovery_values[FSR_DETECTOR_RECOVERY_CAPACITY];
    uint8_t  recovery_head;
    uint8_t  recovery_count;
    uint32_t last_recovery_sample_ms;
    uint32_t last_recovery_check_ms;

    bool     retouch_pending;
    uint32_t retouch_started_ms;
    int32_t  retouch_score;

    uint32_t provisional_started_ms;
    int16_t  provisional_prediction;
    int16_t  provisional_slope;
    int32_t  provisional_score;
    bool     provisional_cancel_pending;
    uint32_t provisional_cancel_started_ms;
} fsr_detector_t;

void fsr_detector_init(fsr_detector_t *detector,
                       const fsr_detector_config_t *config);
void fsr_detector_set_touch_threshold(fsr_detector_t *detector,
                                      uint16_t threshold);
fsr_detector_output_t fsr_detector_calibrate(fsr_detector_t *detector,
                                             int16_t reading,
                                             uint32_t now_ms);
fsr_detector_output_t fsr_detector_step(fsr_detector_t *detector,
                                        int16_t reading,
                                        uint32_t now_ms,
                                        bool motion_recent);
fsr_detector_output_t fsr_detector_output(const fsr_detector_t *detector);
const char *fsr_detector_state_name(fsr_detector_state_t state);
const char *fsr_detector_reason_name(fsr_detector_reason_t reason);
