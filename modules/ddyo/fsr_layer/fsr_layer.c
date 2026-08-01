// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#include "fsr_layer.h"

#include "quantum.h"

ASSERT_COMMUNITY_MODULES_MIN_API_VERSION(1, 0, 0);

#ifdef FSR_ENABLE
#    include "analog.h"
#    include "debug.h"
#    include "send_string.h"
#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
#        include "pointing_device_auto_mouse.h"
#    endif

typedef enum {
    FSR_CALIBRATION_NONE = 0,
    FSR_CALIBRATION_MANUAL_WAIT,
    FSR_CALIBRATION_AUTO,
    FSR_CALIBRATION_MANUAL,
    FSR_CALIBRATION_TIMEOUT,
} fsr_calibration_mode_t;

static bool                   fsr_touched                              = false;
static bool                   fsr_has_baseline                         = false;
static bool                   fsr_active                               = true;
static bool                   fsr_waiting_for_mouse_layer_release      = false;
static uint16_t               fsr_scan_timer                           = 0;
static uint16_t               fsr_debug_timer                          = 0;
static uint16_t               fsr_calibration_due_timer                = 0;
static uint16_t               fsr_touch_threshold_combo_timer          = 0;
static uint32_t               fsr_touch_timer                          = 0;
static int16_t                fsr_baseline                             = 0;
static int16_t                fsr_touch_threshold                      = FSR_THRESHOLD;
static int16_t                fsr_touch_trigger                        = FSR_THRESHOLD;
static int16_t                fsr_release_trigger                      = 0;
static int16_t                fsr_calibration_samples[FSR_CALIBRATE_SAMPLE_COUNT];
static uint8_t                fsr_calibration_count                    = 0;
static uint8_t                fsr_touch_consecutive_count              = 0;
static fsr_calibration_mode_t fsr_calibration_mode                     = FSR_CALIBRATION_NONE;
static int8_t                 fsr_pending_touch_threshold_adjustment   = 0;

static bool fsr_is_sensor_side(void) {
#    ifdef SPLIT_KEYBOARD
    return is_keyboard_left() == (FSR_ON_LEFT_SIDE != 0);
#    else
    return true;
#    endif
}

static bool fsr_auto_calibration_enabled(void) {
#    ifdef FSR_AUTO_CALIBRATE
    return true;
#    else
    return false;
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

static int16_t fsr_clamp_adc(int32_t value) {
    if (value < 0) {
        return 0;
    }
    if (value > 4095) {
        return 4095;
    }
    return (int16_t)value;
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

static void fsr_apply_touch_triggers(void) {
    if (!fsr_has_baseline) {
        return;
    }

    fsr_touch_trigger = fsr_clamp_adc(
        (int32_t)fsr_baseline + fsr_touch_threshold);
    fsr_release_trigger = fsr_clamp_adc(
        (int32_t)fsr_touch_trigger - FSR_RELEASE_THRESHOLD);
    if (fsr_release_trigger >= fsr_touch_trigger) {
        fsr_release_trigger = fsr_touch_trigger > 0 ? fsr_touch_trigger - 1 : 0;
    }
}

static const char *fsr_calibration_mode_name(void) {
    switch (fsr_calibration_mode) {
        case FSR_CALIBRATION_MANUAL_WAIT:
            return "manual-wait";
        case FSR_CALIBRATION_AUTO:
            return "auto";
        case FSR_CALIBRATION_MANUAL:
            return "manual";
        case FSR_CALIBRATION_TIMEOUT:
            return "timeout";
        default:
            return "none";
    }
}

static bool fsr_manual_calibration_active(void) {
    return fsr_calibration_mode == FSR_CALIBRATION_MANUAL_WAIT ||
           fsr_calibration_mode == FSR_CALIBRATION_MANUAL;
}

static void fsr_clear_calibration_samples(void) {
    fsr_calibration_count = 0;
}

static int16_t fsr_calibration_min(void) {
    if (fsr_calibration_count == 0) {
        return 0;
    }

    int16_t minimum = fsr_calibration_samples[0];
    for (uint8_t i = 1; i < fsr_calibration_count; i++) {
        if (fsr_calibration_samples[i] < minimum) {
            minimum = fsr_calibration_samples[i];
        }
    }
    return minimum;
}

static int16_t fsr_calibration_max(void) {
    if (fsr_calibration_count == 0) {
        return 0;
    }

    int16_t maximum = fsr_calibration_samples[0];
    for (uint8_t i = 1; i < fsr_calibration_count; i++) {
        if (fsr_calibration_samples[i] > maximum) {
            maximum = fsr_calibration_samples[i];
        }
    }
    return maximum;
}

static int16_t fsr_calibration_range(void) {
    return fsr_calibration_count > 0
               ? (int16_t)(fsr_calibration_max() - fsr_calibration_min())
               : 0;
}

static int16_t fsr_calibration_median(void) {
    int16_t sorted[FSR_CALIBRATE_SAMPLE_COUNT];
    for (uint8_t i = 0; i < fsr_calibration_count; i++) {
        sorted[i] = fsr_calibration_samples[i];
    }

    for (uint8_t i = 1; i < fsr_calibration_count; i++) {
        int16_t value = sorted[i];
        uint8_t j     = i;
        while (j > 0 && sorted[j - 1] > value) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = value;
    }

    uint8_t middle = fsr_calibration_count / 2;
    if ((fsr_calibration_count % 2) != 0) {
        return sorted[middle];
    }
    return (int16_t)(((int32_t)sorted[middle - 1] + sorted[middle]) / 2);
}

static void fsr_add_calibration_sample(int16_t reading) {
    if (fsr_calibration_count < FSR_CALIBRATE_SAMPLE_COUNT) {
        fsr_calibration_samples[fsr_calibration_count++] = reading;
    }
}

static void fsr_reset_calibration_schedule(void) {
    fsr_calibration_mode      = FSR_CALIBRATION_NONE;
    fsr_calibration_due_timer = timer_read();
    fsr_clear_calibration_samples();
}

static void fsr_calibrate_immediately(int16_t reading) {
    fsr_baseline     = reading;
    fsr_has_baseline = true;
    fsr_apply_touch_triggers();
    fsr_reset_calibration_schedule();
    dprintf("FSR CALIBRATION instant baseline:%d trigger:%d\n", fsr_baseline,
            fsr_touch_trigger);
}

static void fsr_cancel_calibration_for_touch(void) {
    if (fsr_calibration_mode != FSR_CALIBRATION_NONE) {
        dprintf("FSR CALIBRATION canceled mode:%s reason:touch\n",
                fsr_calibration_mode_name());
    }
    fsr_reset_calibration_schedule();
}

static void fsr_commit_calibration(const char *reason) {
    int16_t previous_baseline = fsr_baseline;
    fsr_baseline              = fsr_calibration_median();
    fsr_has_baseline          = true;
    fsr_apply_touch_triggers();
    dprintf("FSR CALIBRATION done mode:%s baseline:%d previous_baseline:%d "
            "range:%d\n",
            reason, fsr_baseline, previous_baseline, fsr_calibration_range());
}

static void fsr_log_status(const char *reason) {
    dprintf("FSR status [%s]\n", reason);
    dprintf("  baseline:%s%d trigger:%d touched:%d layer_on:%d active:%d "
            "touch_threshold:%d calibration:%s\n",
            fsr_has_baseline ? "" : "none/",
            fsr_has_baseline ? fsr_baseline : 0, fsr_touch_trigger,
            fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_touch_threshold, fsr_calibration_mode_name());
    dprintf("  config touch_threshold:%d threshold_step:%d "
            "threshold_combo_ms:%d scan_interval_ms:%d "
            "touch_consecutive_count:%d calibration_interval_ms:%d "
            "touch_timeout_seconds:%d mouse_layer:%d auto_mouse_bridge:%d "
            "automatic_calibration:%d\n",
            fsr_touch_threshold, FSR_DYNAMIC_THRESHOLD_STEP,
            FSR_DYNAMIC_THRESHOLD_COMBO_MS, FSR_SCAN_INTERVAL_MS,
            FSR_TOUCH_CONSECUTIVE_COUNT, FSR_CALIBRATE_INTERVAL_MS,
            FSR_TOUCH_TIMEOUT_SECONDS, fsr_mouse_layer(),
            fsr_auto_mouse_bridge_enabled(), fsr_auto_calibration_enabled());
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

static void fsr_clear_touch_state(void) {
    fsr_touched                         = false;
    fsr_touch_consecutive_count         = 0;
    fsr_touch_timer                     = 0;
    fsr_waiting_for_mouse_layer_release = false;
}

static void fsr_end_touch(void) {
    fsr_touched                         = false;
    fsr_touch_consecutive_count         = 0;
    fsr_touch_timer                     = 0;
    fsr_waiting_for_mouse_layer_release =
        fsr_auto_mouse_bridge_enabled() && fsr_mouse_layer_on();
    if (!fsr_waiting_for_mouse_layer_release) {
        fsr_reset_calibration_schedule();
    }
}

static void fsr_start_manual_calibration(void) {
    if (fsr_touched || fsr_mouse_layer_on() ||
        fsr_waiting_for_mouse_layer_release) {
        dprintln("FSR CALIBRATION manual override releasing active touch");
    }

    /* Manual calibration is an explicit recovery action and takes priority
     * over the current logical touch and Auto Mouse layer state. */
    fsr_clear_touch_state();
    fsr_calibration_mode      = FSR_CALIBRATION_MANUAL_WAIT;
    fsr_calibration_due_timer = timer_read();
    fsr_clear_calibration_samples();
    dprintf("FSR CALIBRATION scheduled mode:manual interval_ms:%d; "
            "stay idle and do not touch the trackball\n",
            FSR_CALIBRATE_INTERVAL_MS);
}

static void fsr_start_calibration_samples(fsr_calibration_mode_t mode) {
    fsr_calibration_mode = mode;
    fsr_clear_calibration_samples();
    dprintf("FSR CALIBRATION start mode:%s\n", fsr_calibration_mode_name());
}

static void fsr_finish_calibration(void) {
    int16_t range = fsr_calibration_range();
    if (range <= FSR_CALIBRATE_MAX_RANGE) {
        fsr_commit_calibration(fsr_calibration_mode_name());
    } else {
        dprintf("FSR CALIBRATION rejected mode:%s range:%d max_range:%d; "
                "untouched signal was not stable\n",
                fsr_calibration_mode_name(), range,
                FSR_CALIBRATE_MAX_RANGE);
    }
    fsr_reset_calibration_schedule();
}

static void fsr_update_calibration(int16_t reading) {
    /* Automatic calibration never filters touch. Manual calibration is an
     * explicit override and suppresses touch until it finishes. */
    if ((!fsr_manual_calibration_active() &&
         (fsr_touched || fsr_mouse_layer_on() ||
          fsr_waiting_for_mouse_layer_release)) ||
        fsr_calibration_mode == FSR_CALIBRATION_TIMEOUT) {
        return;
    }

    if (fsr_calibration_mode == FSR_CALIBRATION_NONE) {
        if (!fsr_auto_calibration_enabled() ||
            timer_elapsed(fsr_calibration_due_timer) <
                FSR_CALIBRATE_INTERVAL_MS) {
            return;
        }
        fsr_start_calibration_samples(FSR_CALIBRATION_AUTO);
    } else if (fsr_calibration_mode == FSR_CALIBRATION_MANUAL_WAIT) {
        if (timer_elapsed(fsr_calibration_due_timer) <
            FSR_CALIBRATE_INTERVAL_MS) {
            return;
        }
        fsr_start_calibration_samples(FSR_CALIBRATION_MANUAL);
    }

    fsr_add_calibration_sample(reading);
    if (fsr_calibration_count >= FSR_CALIBRATE_SAMPLE_COUNT) {
        fsr_finish_calibration();
    }
}

#    if FSR_TOUCH_TIMEOUT_SECONDS > 0
static void fsr_start_timeout_calibration(void) {
    fsr_calibration_mode = FSR_CALIBRATION_TIMEOUT;
    fsr_clear_calibration_samples();
    dprintf("FSR WARNING touch timeout:%ds; calibrating during activation, "
            "then forcing release\n",
            FSR_TOUCH_TIMEOUT_SECONDS);
}

static bool fsr_update_timeout_calibration(int16_t reading) {
    if (fsr_calibration_mode != FSR_CALIBRATION_TIMEOUT) {
        return false;
    }

    fsr_add_calibration_sample(reading);
    if (fsr_calibration_count < FSR_CALIBRATE_SAMPLE_COUNT) {
        return false;
    }

    int16_t range = fsr_calibration_range();
    if (range > FSR_CALIBRATE_MAX_RANGE) {
        dprintf("FSR WARNING timeout calibration range:%d exceeds "
                "max_range:%d; using median for recovery\n",
                range, FSR_CALIBRATE_MAX_RANGE);
    }
    fsr_commit_calibration("timeout");
    fsr_end_touch();
    dprintln("FSR WARNING touch timeout recovery released FSR activation");
    return true;
}
#    endif

static bool fsr_is_touch(int16_t reading) {
    return reading > fsr_touch_trigger;
}

static bool fsr_is_release(int16_t reading) {
    return reading <= fsr_release_trigger;
}

static void fsr_apply_touch_threshold_adjustment(int8_t direction) {
    int16_t previous    = fsr_touch_threshold;
    fsr_touch_threshold = fsr_clamp_touch_threshold(
        (int32_t)fsr_touch_threshold +
        ((int32_t)direction * FSR_DYNAMIC_THRESHOLD_STEP));
    if (fsr_touch_threshold == previous) {
        return;
    }

    fsr_apply_touch_triggers();
    dprintf("FSR touch threshold %d -> %d touch_trigger:%d\n", previous,
            fsr_touch_threshold, fsr_touch_trigger);
}

static void fsr_flush_touch_threshold_adjustment(void) {
    if (fsr_pending_touch_threshold_adjustment != 0 &&
        timer_elapsed(fsr_touch_threshold_combo_timer) >
            FSR_DYNAMIC_THRESHOLD_COMBO_MS) {
        int8_t direction                        = fsr_pending_touch_threshold_adjustment;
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

static void fsr_debug_log(int16_t reading, bool state_changed) {
    if (state_changed) {
        if (fsr_touched) {
            dprintf("FSR TOUCH reading:%d baseline:%d trigger:%d touched:%d "
                    "layer_on:%d active:%d touch_threshold:%d\n",
                    reading, fsr_baseline, fsr_touch_trigger, fsr_touched,
                    fsr_mouse_layer_on(), fsr_active, fsr_touch_threshold);
        } else {
            dprintf("FSR RELEASE reading:%d baseline:%d trigger:%d touched:%d "
                    "layer_on:%d active:%d touch_threshold:%d\n",
                    reading, fsr_baseline, fsr_touch_trigger, fsr_touched,
                    fsr_mouse_layer_on(), fsr_active, fsr_touch_threshold);
        }
        return;
    }

    dprintf("FSR reading:%d baseline:%s%d trigger:%d touched:%d layer_on:%d "
            "active:%d touch_threshold:%d calibration:%s\n",
            reading, fsr_has_baseline ? "" : "none/",
            fsr_has_baseline ? fsr_baseline : 0, fsr_touch_trigger,
            fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_touch_threshold, fsr_calibration_mode_name());
}

bool is_fsr_touched(void) {
    return fsr_active && fsr_touched;
}

#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
bool auto_mouse_activation(report_mouse_t mouse_report) {
    (void)mouse_report;
    return is_fsr_touched();
}
#    endif

void keyboard_post_init_fsr_layer(void) {
#    if defined(FSR_MOUSE_LAYER) && defined(POINTING_DEVICE_AUTO_MOUSE_ENABLE)
    set_auto_mouse_layer(FSR_MOUSE_LAYER);
    set_auto_mouse_enable(true);
#    endif
    dprintf("FSR enabled pin:%d mouse_layer:%d auto_mouse_bridge:%d side:%s "
            "automatic_calibration:%d\n",
            FSR_PIN, fsr_mouse_layer(), fsr_auto_mouse_bridge_enabled(),
            FSR_ON_LEFT_SIDE ? "left" : "right",
            fsr_auto_calibration_enabled());
    if (fsr_auto_calibration_enabled()) {
        dprintf("FSR automatic calibration interval:%dms "
                "sample_count:%d; touch detection remains active\n",
                FSR_CALIBRATE_INTERVAL_MS, FSR_CALIBRATE_SAMPLE_COUNT);
    }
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
                fsr_start_manual_calibration();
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
                fsr_active                             = !fsr_active;
                fsr_pending_touch_threshold_adjustment = 0;
                fsr_clear_touch_state();
                fsr_reset_calibration_schedule();
                dprintf("FSR %s\n", fsr_active ? "enabled" : "disabled");
            }
            return false;
    }
#else
    (void)keycode;
    (void)record;
#endif // FSR_ENABLE
    return true;
}

void housekeeping_task_fsr_layer(void) {
#ifdef FSR_ENABLE
    if (!fsr_is_sensor_side()) {
        return;
    }

    fsr_flush_touch_threshold_adjustment();

    if (!fsr_active) {
        fsr_clear_touch_state();
        return;
    }

    if (fsr_scan_timer != 0 &&
        timer_elapsed(fsr_scan_timer) < FSR_SCAN_INTERVAL_MS) {
        return;
    }
    fsr_scan_timer = timer_read();

    int16_t reading = analogReadPin(FSR_PIN);

    if (!fsr_has_baseline) {
        fsr_calibrate_immediately(reading);
    }

    bool fsr_state_changed              = false;
    bool fsr_touch_candidate            = false;
    bool fsr_manual_calibration_running = fsr_manual_calibration_active();
    if (!fsr_touched && !fsr_manual_calibration_running) {
        if (fsr_is_touch(reading)) {
            fsr_touch_candidate = true;
            if (fsr_touch_consecutive_count == 0) {
                fsr_cancel_calibration_for_touch();
            }
            if (fsr_touch_consecutive_count < FSR_TOUCH_CONSECUTIVE_COUNT) {
                fsr_touch_consecutive_count++;
            }
            if (fsr_touch_consecutive_count >= FSR_TOUCH_CONSECUTIVE_COUNT) {
                fsr_touch_consecutive_count         = 0;
                fsr_touched                         = true;
                fsr_touch_timer                     = timer_read32();
                fsr_waiting_for_mouse_layer_release = false;
                fsr_state_changed                   = true;
            }
        } else {
            fsr_touch_consecutive_count = 0;
        }
    }

    if (!fsr_state_changed && fsr_touched && fsr_is_release(reading)) {
        fsr_end_touch();
        fsr_state_changed = true;
    } else if (!fsr_state_changed && fsr_touched) {
#    if FSR_TOUCH_TIMEOUT_SECONDS > 0
        uint32_t timeout_ms =
            (uint32_t)FSR_TOUCH_TIMEOUT_SECONDS * 1000UL;
        if (fsr_calibration_mode != FSR_CALIBRATION_TIMEOUT &&
            timer_elapsed32(fsr_touch_timer) >= timeout_ms) {
            fsr_start_timeout_calibration();
        }
        if (fsr_update_timeout_calibration(reading)) {
            fsr_state_changed = true;
        }
#    endif
    }

    if (fsr_waiting_for_mouse_layer_release && !fsr_mouse_layer_on()) {
        fsr_waiting_for_mouse_layer_release = false;
        fsr_reset_calibration_schedule();
        dprintln("FSR CALIBRATION timer started after mouse layer release");
    }

    if (fsr_manual_calibration_running ||
        (!fsr_touched && !fsr_touch_candidate)) {
        fsr_update_calibration(reading);
    }

    if (fsr_state_changed || fsr_debug_timer == 0 ||
        timer_elapsed(fsr_debug_timer) >= FSR_DEBUG_INTERVAL_MS) {
        fsr_debug_timer = timer_read();
        fsr_debug_log(reading, fsr_state_changed);
    }
#else
    /* Module linked but inactive until FSR_ENABLE is defined. */
#endif // FSR_ENABLE
}
