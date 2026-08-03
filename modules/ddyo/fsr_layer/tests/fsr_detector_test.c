// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../fsr_detector.h"

#include <assert.h>
#include <stdio.h>

static fsr_detector_config_t test_config(void) {
    return (fsr_detector_config_t){
        .touch_threshold               = 130,
        .release_threshold             = 130,
        .shock_delta                   = 100,
        .baseline_gate                 = 80,
        .baseline_alpha_per_mille      = 100,
        .baseline_up_rate              = 100,
        .baseline_down_rate            = 20,
        .slow_touch_guard              = 20,
        .slow_touch_area               = 2500,
        .slow_touch_leak_per_ms        = 5,
        .touch_fast_duration_ms        = 30,
        .touch_peak_decay_rate         = 100,
        .release_margin                = 40,
        .release_drop                  = 260,
        .release_motion_min_excess     = 40,
        .release_confirm_ms            = 180,
        .recovery_min_ms               = 100,
        .recovery_prediction_window_ms = 120,
        .recovery_max_slope            = 1000,
        .recovery_track_gate           = 80,
        .recovery_sample_interval_ms   = 10,
        .recovery_rearm_min_ms         = 800,
        .recovery_quiet_window_ms      = 600,
        .recovery_quiet_range          = 15,
        .recovery_quiet_slope          = 25,
        .retouch_start_excess          = 15,
        .retouch_anchor_start          = 15,
        .retouch_anchor_min            = 10,
        .retouch_slow_guard            = 10,
        .retouch_area                  = 800,
        .retouch_leak_per_ms           = 1,
        .retouch_pending_timeout_ms    = 300,
        .retouch_fast_excess           = 120,
        .retouch_fast_rise_rate        = 1000,
        .retouch_confirm_ms            = 30,
        .provisional_guard             = 10,
        .provisional_strong_excess     = 50,
        .provisional_area              = 2600,
        .provisional_leak_per_ms       = 1,
        .provisional_cancel_excess     = 10,
        .provisional_cancel_ms         = 60,
        .provisional_timeout_ms        = 300,
    };
}

static fsr_detector_output_t step_for(fsr_detector_t *detector,
                                      uint32_t *now_ms,
                                      int16_t reading,
                                      uint16_t duration_ms,
                                      bool motion_recent) {
    fsr_detector_output_t output = fsr_detector_output(detector);
    for (uint16_t i = 0; i < duration_ms; i++) {
        (*now_ms)++;
        output = fsr_detector_step(detector, reading, *now_ms, motion_recent);
    }
    return output;
}

static void touch(fsr_detector_t *detector, uint32_t *now_ms) {
    fsr_detector_output_t output =
        step_for(detector, now_ms, 3200, 40, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);
}

static void release(fsr_detector_t *detector, uint32_t *now_ms) {
    fsr_detector_output_t output =
        step_for(detector, now_ms, 2600, 190, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_fast_touch_and_confirmed_release(void) {
    fsr_detector_t detector;
    fsr_detector_config_t config = test_config();
    fsr_detector_init(&detector, &config);
    uint32_t now_ms = 1;
    fsr_detector_calibrate(&detector, 3000, now_ms);

    touch(&detector, &now_ms);
    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3000, 100, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_RELEASING);

    output = step_for(&detector, &now_ms, 3200, 5, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);

    release(&detector, &now_ms);
    assert(fsr_detector_output(&detector).baseline == 3000);
}

static void test_release_undershoot_is_quarantined(void) {
    fsr_detector_t detector;
    fsr_detector_config_t config = test_config();
    fsr_detector_init(&detector, &config);
    uint32_t now_ms = 1;
    fsr_detector_calibrate(&detector, 3000, now_ms);
    touch(&detector, &now_ms);
    release(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 2600, 500, false);
    assert(output.state == FSR_DETECTOR_RECOVERY);
    assert(output.baseline == 3000);

    for (int16_t reading = 2601; reading <= 3000; reading++) {
        now_ms++;
        output = fsr_detector_step(&detector, reading, now_ms, false);
    }
    output = step_for(&detector, &now_ms, 3000, 700, false);
    assert(output.state == FSR_DETECTOR_IDLE);
    assert(output.baseline >= 2999 && output.baseline <= 3001);
}

static void test_provisional_retouch_is_bounded(void) {
    fsr_detector_t detector;
    fsr_detector_config_t config = test_config();
    fsr_detector_init(&detector, &config);
    uint32_t now_ms = 1;
    fsr_detector_calibrate(&detector, 3000, now_ms);
    touch(&detector, &now_ms);
    release(&detector, &now_ms);
    step_for(&detector, &now_ms, 3000, 150, false);

    bool saw_provisional = false;
    for (uint16_t i = 0; i < 100; i++) {
        now_ms++;
        fsr_detector_output_t output =
            fsr_detector_step(&detector, 3030, now_ms, true);
        if (output.state == FSR_DETECTOR_PROVISIONAL_TOUCH) {
            saw_provisional = true;
            break;
        }
    }
    assert(saw_provisional);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3000, 310, true);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_motion_without_fsr_evidence_never_touches(void) {
    fsr_detector_t detector;
    fsr_detector_config_t config = test_config();
    fsr_detector_init(&detector, &config);
    uint32_t now_ms = 1;
    fsr_detector_calibrate(&detector, 3000, now_ms);
    touch(&detector, &now_ms);
    release(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3000, 700, true);
    assert(!output.touched);
}

int main(void) {
    test_fast_touch_and_confirmed_release();
    test_release_undershoot_is_quarantined();
    test_provisional_retouch_is_bounded();
    test_motion_without_fsr_evidence_never_touches();
    puts("fsr_detector_test: ok");
    return 0;
}
