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
static bool fsr_detector_initialized               = false;
static bool fsr_touched                            = false;
static bool fsr_active                             = true;
static bool fsr_manual_reset_pending               = false;
static uint16_t fsr_scan_timer                     = 0;
static uint16_t fsr_debug_timer                    = 0;
static uint16_t fsr_touch_jump_combo_timer         = 0;
static uint32_t fsr_scan_count                     = 0;
static uint32_t fsr_scan_time_ms                   = 0;
static uint32_t fsr_touch_timer                    = 0;
static int16_t fsr_last_reading                    = 0;
static int16_t fsr_filtered                        = 0;
static int16_t fsr_anchor                          = 0;
static int16_t fsr_rise                            = 0;
static int16_t fsr_drop                            = 0;
static int16_t fsr_quiet_range                     = 0;
static int16_t fsr_touch_jump                      = FSR_TOUCH_JUMP;
static fsr_detector_state_t fsr_detector_state     = FSR_DETECTOR_IDLE;
static int8_t fsr_pending_touch_jump_adjustment    = 0;
static uint16_t fsr_motion_accumulator             = 0;
static uint32_t fsr_motion_window_started_ms       = 0;
static uint32_t fsr_last_motion_ms                 = 0;
static int32_t fsr_debug_motion_x                  = 0;
static int32_t fsr_debug_motion_y                  = 0;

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

static int16_t fsr_clamp_touch_jump(int32_t value) {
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
        .touch_jump              = fsr_touch_jump,
        .touch_jump_window_ms    = FSR_TOUCH_JUMP_WINDOW_MS,
        .touch_hold_delta        = FSR_TOUCH_HOLD_DELTA,
        .touch_validate_ms       = FSR_TOUCH_VALIDATE_MS,
        .provisional_timeout_ms  = FSR_PROVISIONAL_TIMEOUT_MS,
        .release_drop            = FSR_RELEASE_DROP,
        .release_drop_window_ms  = FSR_RELEASE_DROP_WINDOW_MS,
        .release_confirm_ms      = FSR_RELEASE_CONFIRM_MS,
        .idle_shock_drop         = FSR_IDLE_SHOCK_DROP,
        .recovery_min_ms         = FSR_RECOVERY_MIN_MS,
        .recovery_quiet_window_ms = FSR_RECOVERY_QUIET_WINDOW_MS,
        .recovery_quiet_range    = FSR_RECOVERY_QUIET_RANGE,
        .retouch_jump            = FSR_RETOUCH_JUMP,
    };
}

static void fsr_sync_detector_output(fsr_detector_output_t output) {
    fsr_touched        = output.touched;
    fsr_filtered       = output.filtered;
    fsr_anchor         = output.anchor;
    fsr_rise           = output.rise;
    fsr_drop           = output.drop;
    fsr_quiet_range    = output.quiet_range;
    fsr_detector_state = output.state;
}

static fsr_detector_output_t fsr_reset_detector(int16_t reading,
                                                const char *reason) {
    fsr_detector_output_t output =
        fsr_detector_reset(&fsr_detector, reading, fsr_scan_time_ms);
    fsr_detector_initialized = true;
    fsr_touch_timer          = 0;
    fsr_sync_detector_output(output);
    dprintf("FSR RESET scan:%lu t_ms:%lu mode:%s reading:%d\n",
            (unsigned long)fsr_scan_count,
            (unsigned long)fsr_scan_time_ms, reason, reading);
    return output;
}

static void fsr_log_status(const char *reason) {
    dprintf("FSR status scan:%lu t_ms:%lu [%s]\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            reason);
    dprintf("  reading:%d filtered:%d rise:%d drop:%d anchor:%d touched:%d "
            "layer_on:%d active:%d state:%s quiet_range:%d motion_x:%ld "
            "motion_y:%ld motion_recent:%d touch_jump:%d\n",
            fsr_last_reading, fsr_filtered, fsr_rise, fsr_drop, fsr_anchor,
            fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_detector_state_name(fsr_detector_state), fsr_quiet_range,
            (long)fsr_debug_motion_x, (long)fsr_debug_motion_y,
            fsr_motion_recent(timer_read32()), fsr_touch_jump);
    dprintf("  config scan_interval_ms:%d debug_interval_ms:%d "
            "touch_window_ms:%d touch_validate_ms:%d release_window_ms:%d "
            "release_confirm_ms:%d recovery_min_ms:%d quiet_window_ms:%d "
            "motion_energy:%d motion_window_ms:%d touch_timeout_seconds:%d "
            "mouse_layer:%d auto_mouse_bridge:%d\n",
            FSR_SCAN_INTERVAL_MS, FSR_DEBUG_INTERVAL_MS,
            FSR_TOUCH_JUMP_WINDOW_MS, FSR_TOUCH_VALIDATE_MS,
            FSR_RELEASE_DROP_WINDOW_MS, FSR_RELEASE_CONFIRM_MS,
            FSR_RECOVERY_MIN_MS, FSR_RECOVERY_QUIET_WINDOW_MS,
            FSR_RETOUCH_MOTION_ENERGY, FSR_RETOUCH_MOTION_WINDOW_MS,
            FSR_TOUCH_TIMEOUT_SECONDS, fsr_mouse_layer(),
            fsr_auto_mouse_bridge_enabled());
}

static void fsr_type_touch_jump(void) {
#    ifdef SEND_STRING_ENABLE
    const char *value = get_u16_str((uint16_t)fsr_touch_jump, ' ');
    while (*value == ' ') {
        value++;
    }
    send_string(value);
#    endif
}

static void fsr_report_touch_jump(void) {
    fsr_log_status("touch jump combo");
    fsr_type_touch_jump();
}

static void fsr_request_manual_reset(void) {
    if (fsr_touched || fsr_mouse_layer_on()) {
        dprintf("FSR RESET scan:%lu t_ms:%lu manual override releasing "
                "active touch\n",
                (unsigned long)fsr_scan_count,
                (unsigned long)timer_read32());
    }

    if (fsr_detector_initialized) {
        fsr_scan_time_ms = timer_read32();
        fsr_reset_detector(fsr_last_reading, "manual");
        return;
    }

    fsr_touched              = false;
    fsr_touch_timer          = 0;
    fsr_manual_reset_pending = true;
    dprintf("FSR RESET scan:%lu t_ms:%lu requested; waiting for next %dms "
            "sensor scan\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            FSR_SCAN_INTERVAL_MS);
}

static void fsr_apply_touch_jump_adjustment(int8_t direction) {
    int16_t previous = fsr_touch_jump;
    fsr_touch_jump = fsr_clamp_touch_jump(
        (int32_t)fsr_touch_jump +
        ((int32_t)direction * FSR_DYNAMIC_THRESHOLD_STEP));
    if (fsr_touch_jump == previous) {
        return;
    }

    fsr_detector_set_touch_jump(&fsr_detector, fsr_touch_jump);
    dprintf("FSR touch jump scan:%lu t_ms:%lu touch_jump:%d->%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            previous, fsr_touch_jump);
}

static void fsr_flush_touch_jump_adjustment(void) {
    if (fsr_pending_touch_jump_adjustment != 0 &&
        timer_elapsed(fsr_touch_jump_combo_timer) >
            FSR_DYNAMIC_THRESHOLD_COMBO_MS) {
        int8_t direction = fsr_pending_touch_jump_adjustment;
        fsr_pending_touch_jump_adjustment = 0;
        fsr_apply_touch_jump_adjustment(direction);
    }
}

static void fsr_queue_touch_jump_adjustment(int8_t direction) {
    if (fsr_pending_touch_jump_adjustment != 0) {
        if (fsr_pending_touch_jump_adjustment == -direction &&
            timer_elapsed(fsr_touch_jump_combo_timer) <=
                FSR_DYNAMIC_THRESHOLD_COMBO_MS) {
            fsr_pending_touch_jump_adjustment = 0;
            fsr_report_touch_jump();
            return;
        }
        fsr_apply_touch_jump_adjustment(fsr_pending_touch_jump_adjustment);
    }

    fsr_pending_touch_jump_adjustment = direction;
    fsr_touch_jump_combo_timer        = timer_read();
}

static void fsr_debug_log(int16_t reading, fsr_detector_output_t output) {
    const char *event = "SAMPLE";
    if (output.touched_changed) {
        event = output.touched ? "TOUCH" : "RELEASE";
    } else if (output.state_changed) {
        event = "STATE";
    }

    dprintf("FSR %-7s scan:%10lu t_ms:%10lu reading:%4d filtered:%4d "
            "rise:%4d drop:%4d anchor:%4d touched:%1d layer_on:%1d "
            "active:%1d state:%-15s quiet_range:%3d motion_x:%6ld "
            "motion_y:%6ld motion_recent:%1d touch_jump:%4d reason:%-20s\n",
            event, (unsigned long)fsr_scan_count,
            (unsigned long)fsr_scan_time_ms, reading, fsr_filtered, fsr_rise,
            fsr_drop, fsr_anchor, fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_detector_state_name(fsr_detector_state), fsr_quiet_range,
            (long)fsr_debug_motion_x, (long)fsr_debug_motion_y,
            fsr_motion_recent(fsr_scan_time_ms), fsr_touch_jump,
            fsr_detector_reason_name(output.reason));
    fsr_debug_motion_x = 0;
    fsr_debug_motion_y = 0;
}

static bool fsr_motion_recent(uint32_t now_ms) {
#    if FSR_RETOUCH_MOTION_ENERGY > 0
    return fsr_last_motion_ms != 0 &&
           now_ms - fsr_last_motion_ms <= FSR_RETOUCH_MOTION_WINDOW_MS;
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
#    if FSR_RETOUCH_MOTION_ENERGY > 0
    uint32_t now_ms = timer_read32();
    if (fsr_motion_window_started_ms == 0 ||
        timer_elapsed32(fsr_motion_window_started_ms) >
            FSR_RETOUCH_MOTION_ACCUMULATION_MS) {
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
    if (fsr_motion_accumulator >= FSR_RETOUCH_MOTION_ENERGY) {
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
                fsr_request_manual_reset();
            }
            return false;
        case FSR_THRESHOLD_DOWN:
            if (record->event.pressed) {
                fsr_queue_touch_jump_adjustment(-1);
            }
            return false;
        case FSR_THRESHOLD_UP:
            if (record->event.pressed) {
                fsr_queue_touch_jump_adjustment(1);
            }
            return false;
        case FSR_TOG:
            if (record->event.pressed) {
                fsr_active = !fsr_active;
                fsr_pending_touch_jump_adjustment = 0;
                fsr_manual_reset_pending          = false;
                fsr_detector_initialized          = false;
                fsr_touched                       = false;
                fsr_touch_timer                   = 0;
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

    fsr_flush_touch_jump_adjustment();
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
    if (fsr_manual_reset_pending) {
        fsr_manual_reset_pending = false;
        output = fsr_reset_detector(reading, "manual");
    } else if (!fsr_detector_initialized) {
        output = fsr_reset_detector(reading, "connect");
    } else {
        output = fsr_detector_step(&fsr_detector, reading, fsr_scan_time_ms,
                                   fsr_motion_recent(fsr_scan_time_ms));
        fsr_sync_detector_output(output);
        if (output.touched_changed) {
            fsr_touch_timer = output.touched ? fsr_scan_time_ms : 0;
        }
    }

#    if FSR_TOUCH_TIMEOUT_SECONDS > 0
    if (fsr_touched && fsr_touch_timer != 0) {
        uint32_t timeout_ms = (uint32_t)FSR_TOUCH_TIMEOUT_SECONDS * 1000UL;
        if (timer_elapsed32(fsr_touch_timer) >= timeout_ms) {
            dprintf("FSR WARNING scan:%lu t_ms:%lu touch_timeout:%ds; "
                    "resetting detector and forcing release\n",
                    (unsigned long)fsr_scan_count,
                    (unsigned long)fsr_scan_time_ms,
                    FSR_TOUCH_TIMEOUT_SECONDS);
            output = fsr_reset_detector(reading, "timeout");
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
