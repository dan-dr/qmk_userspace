// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "fsr_layer.h"

#include "fsr_detector.h"
#include "quantum.h"

ASSERT_COMMUNITY_MODULES_MIN_API_VERSION(1, 1, 0);

#ifdef FSR_ENABLE
#    include "analog.h"
#    include "debug.h"
#    include "send_string.h"
#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
#        include "pointing_device_auto_mouse.h"
#    endif

static fsr_detector_t fsr_detector;
static bool           fsr_detector_initialized                = false;
static bool           fsr_touched                             = false;
static bool           fsr_active                              = true;
static bool           fsr_manual_calibration_pending          = false;
static uint16_t       fsr_scan_timer                          = 0;
static uint16_t       fsr_debug_timer                         = 0;
static uint16_t       fsr_touch_threshold_combo_timer         = 0;
static uint32_t       fsr_scan_count                          = 0;
static uint32_t       fsr_scan_time_ms                        = 0;
static uint32_t       fsr_touch_timer                         = 0;
static int16_t        fsr_last_reading                        = 0;
static int16_t        fsr_reference                           = 0;
static int16_t        fsr_touch_threshold                     = FSR_THRESHOLD;
static int16_t        fsr_touch_trigger                       = FSR_THRESHOLD;
static int16_t        fsr_release_level                       = 0;
static int16_t        fsr_recovery_prediction                 = 0;
static int16_t        fsr_filtered                            = 0;
static fsr_detector_state_t fsr_detector_state                = FSR_DETECTOR_IDLE;
static int8_t         fsr_pending_touch_threshold_adjustment  = 0;
static uint16_t       fsr_motion_accumulator                  = 0;
static uint32_t       fsr_motion_window_started_ms            = 0;
static uint32_t       fsr_last_motion_ms                      = 0;
static int32_t        fsr_debug_motion_x                      = 0;
static int32_t        fsr_debug_motion_y                      = 0;

static bool fsr_motion_recent(uint32_t now_ms);

static bool fsr_is_sensor_side(void) {
#    ifdef SPLIT_KEYBOARD
    return is_keyboard_left() == (FSR_ON_LEFT_SIDE != 0);
#    else
    return true;
#    endif
}

static bool fsr_mouse_layer_on(void) {
#    ifdef FSR_MOUSE_LAYER
    return layer_state_is(FSR_MOUSE_LAYER);
#    else
    return false;
#    endif
}

static int16_t fsr_mouse_layer(void) {
#    ifdef FSR_MOUSE_LAYER
    return FSR_MOUSE_LAYER;
#    else
    return -1;
#    endif
}

static bool fsr_auto_mouse_bridge_enabled(void) {
#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
    return true;
#    else
    return false;
#    endif
}

static int16_t fsr_clamp_touch_threshold(int32_t value) {
    if (value < 1) {
        return 1;
    }
    if (value > 4095) {
        return 4095;
    }
    return (int16_t)value;
}

static fsr_detector_config_t fsr_detector_config(void) {
    return (fsr_detector_config_t){
        .touch_threshold                = fsr_touch_threshold,
        .release_threshold              = FSR_RELEASE_THRESHOLD,
        .shock_delta                    = FSR_SHOCK_DELTA,
        .baseline_gate                  = FSR_BASELINE_GATE,
        .baseline_alpha_per_mille       = FSR_BASELINE_ALPHA_PER_MILLE,
        .baseline_up_rate               = FSR_BASELINE_UP_RATE,
        .baseline_down_rate             = FSR_BASELINE_DOWN_RATE,
        .slow_touch_guard               = FSR_SLOW_TOUCH_GUARD,
        .slow_touch_area                = FSR_SLOW_TOUCH_AREA,
        .slow_touch_leak_per_ms         = FSR_SLOW_TOUCH_LEAK_PER_MS,
        .touch_fast_duration_ms         = FSR_TOUCH_FAST_DURATION_MS,
        .touch_peak_decay_rate          = FSR_TOUCH_PEAK_DECAY_RATE,
        .release_margin                 = FSR_RELEASE_MARGIN,
        .release_drop                   = FSR_RELEASE_DROP,
        .release_motion_min_excess      = FSR_RELEASE_MOTION_MIN_EXCESS,
        .release_confirm_ms             = FSR_RELEASE_CONFIRM_MS,
        .recovery_min_ms                = FSR_RECOVERY_MIN_MS,
        .recovery_prediction_window_ms  = FSR_RECOVERY_PREDICTION_WINDOW_MS,
        .recovery_max_slope             = FSR_RECOVERY_MAX_SLOPE,
        .recovery_track_gate            = FSR_RECOVERY_TRACK_GATE,
        .recovery_sample_interval_ms    = FSR_RECOVERY_SAMPLE_INTERVAL_MS,
        .recovery_rearm_min_ms          = FSR_RECOVERY_REARM_MIN_MS,
        .recovery_quiet_window_ms       = FSR_RECOVERY_QUIET_WINDOW_MS,
        .recovery_quiet_range           = FSR_RECOVERY_QUIET_RANGE,
        .recovery_quiet_slope           = FSR_RECOVERY_QUIET_SLOPE,
        .retouch_start_excess           = FSR_RETOUCH_START_EXCESS,
        .retouch_anchor_start           = FSR_RETOUCH_ANCHOR_START,
        .retouch_anchor_min             = FSR_RETOUCH_ANCHOR_MIN,
        .retouch_slow_guard             = FSR_RETOUCH_SLOW_GUARD,
        .retouch_area                   = FSR_RETOUCH_AREA,
        .retouch_leak_per_ms            = FSR_RETOUCH_LEAK_PER_MS,
        .retouch_pending_timeout_ms     = FSR_RETOUCH_PENDING_TIMEOUT_MS,
        .retouch_fast_excess            = FSR_RETOUCH_FAST_EXCESS,
        .retouch_fast_rise_rate         = FSR_RETOUCH_FAST_RISE_RATE,
        .retouch_confirm_ms             = FSR_RETOUCH_CONFIRM_MS,
        .provisional_guard              = FSR_PROVISIONAL_GUARD,
        .provisional_strong_excess      = FSR_PROVISIONAL_STRONG_EXCESS,
        .provisional_area               = FSR_PROVISIONAL_AREA,
        .provisional_leak_per_ms        = FSR_PROVISIONAL_LEAK_PER_MS,
        .provisional_cancel_excess      = FSR_PROVISIONAL_CANCEL_EXCESS,
        .provisional_cancel_ms          = FSR_PROVISIONAL_CANCEL_MS,
        .provisional_timeout_ms         = FSR_PROVISIONAL_TIMEOUT_MS,
    };
}

static void fsr_sync_detector_output(fsr_detector_output_t output) {
    fsr_touched             = output.touched;
    fsr_reference           = output.baseline;
    fsr_touch_trigger       = output.touch_trigger;
    fsr_release_level       = output.release_level;
    fsr_recovery_prediction = output.recovery_prediction;
    fsr_filtered            = output.filtered;
    fsr_detector_state      = output.state;
}

static fsr_detector_output_t fsr_calibrate(int16_t reading, const char *reason) {
    fsr_detector_output_t output =
        fsr_detector_calibrate(&fsr_detector, reading, fsr_scan_time_ms);
    fsr_detector_initialized = true;
    fsr_touch_timer          = 0;
    fsr_sync_detector_output(output);
    dprintf("FSR CALIBRATION scan:%lu t_ms:%lu mode:%s baseline:%d "
            "trigger:%d\n",
            (unsigned long)fsr_scan_count,
            (unsigned long)fsr_scan_time_ms, reason, fsr_reference,
            fsr_touch_trigger);
    return output;
}

static void fsr_log_status(const char *reason) {
    dprintf("FSR status scan:%lu t_ms:%lu [%s]\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            reason);
    dprintf("  reading:%d baseline:%d trigger:%d touched:%d layer_on:%d "
            "active:%d state:%s filtered:%d release_level:%d prediction:%d "
            "motion_x:%ld motion_y:%ld motion_recent:%d touch_threshold:%d\n",
            fsr_last_reading, fsr_reference, fsr_touch_trigger, fsr_touched,
            fsr_mouse_layer_on(), fsr_active,
            fsr_detector_state_name(fsr_detector_state), fsr_filtered,
            fsr_release_level, fsr_recovery_prediction,
            (long)fsr_debug_motion_x, (long)fsr_debug_motion_y,
            fsr_motion_recent(timer_read32()), fsr_touch_threshold);
    dprintf("  config scan_interval_ms:%d debug_interval_ms:%d "
            "touch_duration_ms:%d release_confirm_ms:%d "
            "recovery_rearm_ms:%d provisional_timeout_ms:%d "
            "motion_threshold:%d motion_window_ms:%d touch_timeout_seconds:%d "
            "mouse_layer:%d auto_mouse_bridge:%d\n",
            FSR_SCAN_INTERVAL_MS, FSR_DEBUG_INTERVAL_MS,
            FSR_TOUCH_FAST_DURATION_MS, FSR_RELEASE_CONFIRM_MS,
            FSR_RECOVERY_REARM_MIN_MS, FSR_PROVISIONAL_TIMEOUT_MS,
            FSR_MOTION_THRESHOLD, FSR_MOTION_WINDOW_MS,
            FSR_TOUCH_TIMEOUT_SECONDS, fsr_mouse_layer(),
            fsr_auto_mouse_bridge_enabled());
}

static void fsr_type_touch_threshold(void) {
#    ifdef SEND_STRING_ENABLE
    const char *threshold = get_u16_str((uint16_t)fsr_touch_threshold, ' ');
    while (*threshold == ' ') {
        threshold++;
    }
    send_string(threshold);
#    endif
}

static void fsr_report_touch_threshold(void) {
    fsr_log_status("touch threshold combo");
    fsr_type_touch_threshold();
}

static void fsr_request_manual_calibration(void) {
    if (fsr_touched || fsr_mouse_layer_on()) {
        dprintf("FSR CALIBRATION scan:%lu t_ms:%lu manual override releasing "
                "active touch\n",
                (unsigned long)fsr_scan_count,
                (unsigned long)timer_read32());
    }

    if (fsr_detector_initialized) {
        fsr_scan_time_ms = timer_read32();
        fsr_calibrate(fsr_last_reading, "manual");
        return;
    }

    fsr_touched                    = false;
    fsr_touch_timer                = 0;
    fsr_manual_calibration_pending = true;
    dprintf("FSR CALIBRATION scan:%lu t_ms:%lu requested; stay idle and do "
            "not touch until the next %dms sensor scan\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            FSR_SCAN_INTERVAL_MS);
}

static void fsr_apply_touch_threshold_adjustment(int8_t direction) {
    int16_t previous    = fsr_touch_threshold;
    fsr_touch_threshold = fsr_clamp_touch_threshold(
        (int32_t)fsr_touch_threshold +
        ((int32_t)direction * FSR_DYNAMIC_THRESHOLD_STEP));
    if (fsr_touch_threshold == previous) {
        return;
    }

    fsr_detector_set_touch_threshold(&fsr_detector, fsr_touch_threshold);
    if (fsr_detector_initialized) {
        fsr_sync_detector_output(fsr_detector_output(&fsr_detector));
    }
    dprintf("FSR threshold scan:%lu t_ms:%lu touch_threshold:%d->%d "
            "touch_trigger:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            previous, fsr_touch_threshold, fsr_touch_trigger);
}

static void fsr_flush_touch_threshold_adjustment(void) {
    if (fsr_pending_touch_threshold_adjustment != 0 &&
        timer_elapsed(fsr_touch_threshold_combo_timer) >
            FSR_DYNAMIC_THRESHOLD_COMBO_MS) {
        int8_t direction = fsr_pending_touch_threshold_adjustment;
        fsr_pending_touch_threshold_adjustment = 0;
        fsr_apply_touch_threshold_adjustment(direction);
    }
}

static void fsr_queue_touch_threshold_adjustment(int8_t direction) {
    if (fsr_pending_touch_threshold_adjustment != 0) {
        if (fsr_pending_touch_threshold_adjustment == -direction &&
            timer_elapsed(fsr_touch_threshold_combo_timer) <=
                FSR_DYNAMIC_THRESHOLD_COMBO_MS) {
            fsr_pending_touch_threshold_adjustment = 0;
            fsr_report_touch_threshold();
            return;
        }
        fsr_apply_touch_threshold_adjustment(
            fsr_pending_touch_threshold_adjustment);
    }

    fsr_pending_touch_threshold_adjustment = direction;
    fsr_touch_threshold_combo_timer        = timer_read();
}

static void fsr_debug_log(int16_t reading,
                          fsr_detector_output_t output) {
    const char *event = "";
    if (output.touched_changed) {
        event = output.touched ? " TOUCH" : " RELEASE";
    } else if (output.state_changed) {
        event = " STATE";
    }

    dprintf("FSR%s scan:%lu t_ms:%lu reading:%d baseline:%d trigger:%d "
            "touched:%d layer_on:%d active:%d state:%s filtered:%d "
            "release_level:%d prediction:%d motion_x:%ld motion_y:%ld "
            "motion_recent:%d touch_threshold:%d reason:%s\n",
            event, (unsigned long)fsr_scan_count,
            (unsigned long)fsr_scan_time_ms, reading, fsr_reference,
            fsr_touch_trigger, fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_detector_state_name(fsr_detector_state), fsr_filtered,
            fsr_release_level, fsr_recovery_prediction,
            (long)fsr_debug_motion_x, (long)fsr_debug_motion_y,
            fsr_motion_recent(fsr_scan_time_ms), fsr_touch_threshold,
            fsr_detector_reason_name(output.reason));
    fsr_debug_motion_x = 0;
    fsr_debug_motion_y = 0;
}

static bool fsr_motion_recent(uint32_t now_ms) {
#    if FSR_MOTION_THRESHOLD > 0
    return fsr_last_motion_ms != 0 &&
           now_ms - fsr_last_motion_ms <= FSR_MOTION_WINDOW_MS;
#    else
    (void)now_ms;
    return false;
#    endif
}

static void fsr_record_motion(report_mouse_t report) {
    if (!fsr_active) {
        return;
    }
    fsr_debug_motion_x += report.x;
    fsr_debug_motion_y += report.y;
#    if FSR_MOTION_THRESHOLD > 0
    uint32_t now_ms = timer_read32();
    if (fsr_motion_window_started_ms == 0 ||
        timer_elapsed32(fsr_motion_window_started_ms) >
            FSR_MOTION_ACCUMULATION_MS) {
        fsr_motion_window_started_ms = now_ms;
        fsr_motion_accumulator       = 0;
    }

    int16_t x = report.x;
    int16_t y = report.y;
    uint16_t movement = (uint16_t)(x < 0 ? -x : x) +
                        (uint16_t)(y < 0 ? -y : y);
    if (UINT16_MAX - fsr_motion_accumulator < movement) {
        fsr_motion_accumulator = UINT16_MAX;
    } else {
        fsr_motion_accumulator += movement;
    }
    if (fsr_motion_accumulator >= FSR_MOTION_THRESHOLD) {
        fsr_last_motion_ms           = now_ms;
        fsr_motion_window_started_ms = now_ms;
        fsr_motion_accumulator       = 0;
    }
#    else
    (void)report;
#    endif
}

bool is_fsr_touched(void) {
    return fsr_active && fsr_touched;
}

#    if defined(POINTING_DEVICE_ENABLE)
report_mouse_t pointing_device_task_fsr_layer(report_mouse_t mouse_report) {
    fsr_record_motion(mouse_report);
    return pointing_device_task_fsr_layer_kb(mouse_report);
}
#    endif

#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
bool auto_mouse_activation(report_mouse_t mouse_report) {
    (void)mouse_report;
    return is_fsr_touched();
}
#    endif

void keyboard_post_init_fsr_layer(void) {
    fsr_detector_config_t config = fsr_detector_config();
    fsr_detector_init(&fsr_detector, &config);
#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
    set_auto_mouse_layer(FSR_MOUSE_LAYER);
    set_auto_mouse_enable(true);
#    endif
    dprintf("FSR enabled scan:%lu t_ms:%lu pin:%d mouse_layer:%d "
            "auto_mouse_bridge:%d side:%s scan_interval_ms:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            FSR_PIN, fsr_mouse_layer(), fsr_auto_mouse_bridge_enabled(),
            FSR_ON_LEFT_SIDE ? "left" : "right", FSR_SCAN_INTERVAL_MS);
    fsr_log_status("connect");
}

#endif // FSR_ENABLE

#ifndef FSR_ENABLE
bool is_fsr_touched(void) {
    return false;
}
#endif

bool process_record_fsr_layer(uint16_t keycode, keyrecord_t *record) {
#ifdef FSR_ENABLE
    if (!fsr_is_sensor_side()) {
        return true;
    }

    switch (keycode) {
        case FSR_CAL:
            if (record->event.pressed) {
                fsr_request_manual_calibration();
            }
            return false;
        case FSR_THRESHOLD_DOWN:
            if (record->event.pressed) {
                fsr_queue_touch_threshold_adjustment(-1);
            }
            return false;
        case FSR_THRESHOLD_UP:
            if (record->event.pressed) {
                fsr_queue_touch_threshold_adjustment(1);
            }
            return false;
        case FSR_TOG:
            if (record->event.pressed) {
                fsr_active = !fsr_active;
                fsr_pending_touch_threshold_adjustment = 0;
                fsr_manual_calibration_pending         = false;
                fsr_detector_initialized               = false;
                fsr_touched                            = false;
                fsr_touch_timer                        = 0;
                fsr_detector_config_t config = fsr_detector_config();
                fsr_detector_init(&fsr_detector, &config);
                dprintf("FSR scan:%lu t_ms:%lu %s\n",
                        (unsigned long)fsr_scan_count,
                        (unsigned long)timer_read32(),
                        fsr_active ? "enabled" : "disabled");
            }
            return false;
    }
#else
    (void)keycode;
    (void)record;
#endif
    return true;
}

void housekeeping_task_fsr_layer(void) {
#ifdef FSR_ENABLE
    if (!fsr_is_sensor_side()) {
        return;
    }

    fsr_flush_touch_threshold_adjustment();
    if (!fsr_active) {
        fsr_touched = false;
        return;
    }

    if (fsr_scan_timer != 0 &&
        timer_elapsed(fsr_scan_timer) < FSR_SCAN_INTERVAL_MS) {
        return;
    }
    fsr_scan_timer = timer_read();

    int16_t reading = analogReadPin(FSR_PIN);
    fsr_scan_count++;
    fsr_scan_time_ms = timer_read32();
    fsr_last_reading = reading;

    fsr_detector_output_t output;
    if (fsr_manual_calibration_pending) {
        fsr_manual_calibration_pending = false;
        output = fsr_calibrate(reading, "manual");
    } else if (!fsr_detector_initialized) {
        output = fsr_calibrate(reading, "connect");
    } else {
        output = fsr_detector_step(&fsr_detector, reading, fsr_scan_time_ms,
                                   fsr_motion_recent(fsr_scan_time_ms));
        fsr_sync_detector_output(output);
        if (output.touched_changed) {
            fsr_touch_timer = output.touched ? fsr_scan_time_ms : 0;
        }

        if (output.reason == FSR_DETECTOR_REASON_RECOVERY_COMPLETE) {
            dprintf("FSR CALIBRATION scan:%lu t_ms:%lu mode:auto baseline:%d "
                    "trigger:%d\n",
                    (unsigned long)fsr_scan_count,
                    (unsigned long)fsr_scan_time_ms, fsr_reference,
                    fsr_touch_trigger);
        }
    }

#    if FSR_TOUCH_TIMEOUT_SECONDS > 0
    if (fsr_touched && fsr_touch_timer != 0) {
        uint32_t timeout_ms = (uint32_t)FSR_TOUCH_TIMEOUT_SECONDS * 1000UL;
        if (timer_elapsed32(fsr_touch_timer) >= timeout_ms) {
            dprintf("FSR WARNING scan:%lu t_ms:%lu touch_timeout:%ds; "
                    "calibrating and forcing release\n",
                    (unsigned long)fsr_scan_count,
                    (unsigned long)fsr_scan_time_ms,
                    FSR_TOUCH_TIMEOUT_SECONDS);
            bool was_touched = fsr_touched;
            output           = fsr_calibrate(reading, "timeout");
            output.touched_changed = was_touched;
            output.state_changed   = true;
        }
    }
#    endif

    if (output.touched_changed || output.state_changed ||
        fsr_debug_timer == 0 ||
        timer_elapsed(fsr_debug_timer) >= FSR_DEBUG_INTERVAL_MS) {
        fsr_debug_timer = timer_read();
        fsr_debug_log(reading, output);
    }
#else
    /* Module linked but inactive until FSR_ENABLE is defined. */
#endif
}
