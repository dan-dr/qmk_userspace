// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "../fsr_detector.h"

#include <assert.h>
#include <stdio.h>

static fsr_detector_config_t test_config(void) {
    return (fsr_detector_config_t){
        .touch_jump              = 30,
        .touch_jump_window_ms    = 5,
        .touch_hold_delta        = 15,
        .touch_validate_ms       = 20,
        .provisional_timeout_ms  = 150,
        .release_drop            = 50,
        .release_drop_window_ms  = 5,
        .release_confirm_ms      = 60,
        .idle_shock_drop         = 50,
        .recovery_min_ms         = 150,
        .recovery_quiet_window_ms = 50,
        .recovery_quiet_range    = 10,
        .retouch_jump            = 15,
    };
}

static fsr_detector_output_t step(fsr_detector_t *detector,
                                  uint32_t *now_ms,
                                  int16_t reading,
                                  bool motion_recent) {
    (*now_ms)++;
    return fsr_detector_step(detector, reading, *now_ms, motion_recent);
}

static fsr_detector_output_t step_for(fsr_detector_t *detector,
                                      uint32_t *now_ms,
                                      int16_t reading,
                                      uint16_t duration_ms,
                                      bool motion_recent) {
    fsr_detector_output_t output = fsr_detector_output(detector);
    for (uint16_t i = 0; i < duration_ms; i++) {
        output = step(detector, now_ms, reading, motion_recent);
    }
    return output;
}

static void reset_detector(fsr_detector_t *detector, uint32_t *now_ms) {
    fsr_detector_config_t config = test_config();
    fsr_detector_init(detector, &config);
    *now_ms = 1;
    fsr_detector_output_t output =
        fsr_detector_reset(detector, 3000, *now_ms);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_IDLE);
}

static void confirm_touch(fsr_detector_t *detector, uint32_t *now_ms) {
    fsr_detector_output_t output = step_for(detector, now_ms, 3040, 2, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_PROVISIONAL_TOUCH);

    output = step_for(detector, now_ms, 3040, 20, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);
}

static void confirm_release(fsr_detector_t *detector, uint32_t *now_ms) {
    fsr_detector_output_t output = step_for(detector, now_ms, 2980, 2, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_RELEASE_PENDING);

    output = step_for(detector, now_ms, 2980, 60, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_fast_touch_requires_validation(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3040, 2, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_PROVISIONAL_TOUCH);

    output = step_for(&detector, &now_ms, 3040, 19, false);
    assert(!output.touched);
    output = step(&detector, &now_ms, 3040, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);
}

static void test_idle_negative_shock_quarantines_rebound(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    fsr_detector_reset(&detector, 3080, ++now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 2962, 2, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
    assert(output.reason == FSR_DETECTOR_REASON_IDLE_SHOCK);

    output = step_for(&detector, &now_ms, 3063, 30, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_unvalidated_positive_edge_is_bounded(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3040, 2, false);
    assert(output.state == FSR_DETECTOR_PROVISIONAL_TOUCH);
    assert(!output.touched);

    step_for(&detector, &now_ms, 3000, 2, false);
    output = step_for(&detector, &now_ms, 3000, 150, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_contact_drop_rebound_rejects_release(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 2980, 2, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_RELEASE_PENDING);

    step_for(&detector, &now_ms, 2980, 10, false);
    output = step_for(&detector, &now_ms, 3030, 2, false);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);
    assert(output.reason == FSR_DETECTOR_REASON_RELEASE_REJECTED);
}

static void test_persistent_drop_confirms_release(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);
    confirm_release(&detector, &now_ms);
}

static void test_motion_does_not_block_release(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 2980, 2, true);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_RELEASE_PENDING);

    output = step_for(&detector, &now_ms, 2980, 60, true);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);
}

static void test_recovery_retouch_requires_motion_and_edge(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);
    confirm_release(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3020, 2, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_RECOVERY);

    step_for(&detector, &now_ms, 2980, 6, false);
    output = step_for(&detector, &now_ms, 3000, 2, true);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_PROVISIONAL_TOUCH);
    assert(output.reason == FSR_DETECTOR_REASON_RETOUCH_PROVISIONAL);

    output = step_for(&detector, &now_ms, 3000, 20, true);
    assert(output.touched);
    assert(output.state == FSR_DETECTOR_TOUCHED);
}

static void test_quiet_recovery_rearms_idle(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);
    confirm_release(&detector, &now_ms);

    fsr_detector_output_t output =
        step_for(&detector, &now_ms, 3000, 150, false);
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_IDLE);
    assert(output.reason == FSR_DETECTOR_REASON_RECOVERY_COMPLETE);
}

static void test_option_a_misses_gradual_light_touch(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);

    fsr_detector_output_t output = fsr_detector_output(&detector);
    for (int16_t reading = 3002; reading <= 3020; reading += 2) {
        output = step_for(&detector, &now_ms, reading, 10, true);
    }
    assert(!output.touched);
    assert(output.state == FSR_DETECTOR_IDLE);
}

static void test_reset_forces_release(void) {
    fsr_detector_t detector;
    uint32_t now_ms;
    reset_detector(&detector, &now_ms);
    confirm_touch(&detector, &now_ms);

    fsr_detector_output_t output =
        fsr_detector_reset(&detector, 3040, ++now_ms);
    assert(!output.touched);
    assert(output.touched_changed);
    assert(output.state == FSR_DETECTOR_IDLE);
}

int main(void) {
    test_fast_touch_requires_validation();
    test_idle_negative_shock_quarantines_rebound();
    test_unvalidated_positive_edge_is_bounded();
    test_contact_drop_rebound_rejects_release();
    test_persistent_drop_confirms_release();
    test_motion_does_not_block_release();
    test_recovery_retouch_requires_motion_and_edge();
    test_quiet_recovery_rearms_idle();
    test_option_a_misses_gradual_light_touch();
    test_reset_forces_release();
    puts("fsr_detector_test: ok");
    return 0;
}
