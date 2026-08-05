// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

#define FSR_DETECTOR_HISTORY_CAPACITY 128

typedef enum {
    FSR_DETECTOR_IDLE,
    FSR_DETECTOR_PROVISIONAL_TOUCH,
    FSR_DETECTOR_TOUCHED,
    FSR_DETECTOR_RELEASE_PENDING,
    FSR_DETECTOR_RECOVERY,
} fsr_detector_state_t;

typedef enum {
    FSR_DETECTOR_REASON_NONE,
    FSR_DETECTOR_REASON_RESET,
    FSR_DETECTOR_REASON_IDLE_SHOCK,
    FSR_DETECTOR_REASON_TOUCH_PROVISIONAL,
    FSR_DETECTOR_REASON_TOUCH_CONFIRMED,
    FSR_DETECTOR_REASON_PROVISIONAL_REJECTED,
    FSR_DETECTOR_REASON_RELEASE_PENDING,
    FSR_DETECTOR_REASON_RELEASE_REJECTED,
    FSR_DETECTOR_REASON_RELEASE_CONFIRMED,
    FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL,
    FSR_DETECTOR_REASON_RECOVERY_COMPLETE,
} fsr_detector_reason_t;

typedef struct {
    uint16_t touch_jump;
    uint16_t touch_jump_window_ms;
    uint16_t touch_hold_delta;
    uint16_t touch_validate_ms;
    uint16_t provisional_timeout_ms;
    uint16_t release_drop;
    uint16_t release_drop_window_ms;
    uint16_t release_confirm_ms;
    uint16_t idle_shock_drop;
    uint16_t recovery_min_ms;
    uint16_t recovery_quiet_window_ms;
    uint16_t recovery_quiet_range;
    uint16_t retouch_jump;
} fsr_detector_config_t;

typedef struct {
    int16_t filtered;
    int16_t anchor;
    int16_t rise;
    int16_t drop;
    int16_t quiet_range;
    bool touched;
    bool touched_changed;
    bool state_changed;
    fsr_detector_state_t state;
    fsr_detector_reason_t reason;
} fsr_detector_output_t;

typedef struct {
    fsr_detector_config_t config;
    fsr_detector_state_t state;
    bool initialized;
    bool touched;

    uint32_t state_started_ms;
    uint32_t validation_started_ms;
    bool validation_pending;

    int16_t raw_samples[3];
    uint8_t raw_sample_count;
    uint8_t raw_sample_index;
    int16_t filtered;

    uint32_t history_times[FSR_DETECTOR_HISTORY_CAPACITY];
    int16_t history_values[FSR_DETECTOR_HISTORY_CAPACITY];
    uint8_t history_head;
    uint8_t history_count;

    int16_t touch_anchor;
    int16_t release_anchor;
    int16_t release_level;
    int16_t recovery_anchor;
    int16_t rise;
    int16_t drop;
    int16_t quiet_range;
} fsr_detector_t;

void fsr_detector_init(fsr_detector_t *detector,
                       const fsr_detector_config_t *config);
void fsr_detector_set_touch_jump(fsr_detector_t *detector,
                                 uint16_t touch_jump);
fsr_detector_output_t fsr_detector_reset(fsr_detector_t *detector,
                                         int16_t reading,
                                         uint32_t now_ms);
fsr_detector_output_t fsr_detector_step(fsr_detector_t *detector,
                                        int16_t reading,
                                        uint32_t now_ms,
                                        bool motion_recent);
fsr_detector_output_t fsr_detector_output(const fsr_detector_t *detector);
const char *fsr_detector_state_name(fsr_detector_state_t state);
const char *fsr_detector_reason_name(fsr_detector_reason_t reason);
