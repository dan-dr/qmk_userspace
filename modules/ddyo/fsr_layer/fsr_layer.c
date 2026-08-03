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

static bool     fsr_touched                            = false;
static bool     fsr_has_reference                      = false;
static bool     fsr_active                             = true;
static bool     fsr_manual_calibration_pending         = false;
static uint16_t fsr_scan_timer                         = 0;
static uint16_t fsr_debug_timer                        = 0;
static uint16_t fsr_touch_threshold_combo_timer        = 0;
static uint32_t fsr_scan_count                         = 0;
static uint32_t fsr_scan_time_ms                       = 0;
static uint32_t fsr_touch_timer                        = 0;
static int16_t  fsr_reference                          = 0;
static int16_t  fsr_touch_threshold                    = FSR_THRESHOLD;
static int16_t  fsr_touch_trigger                      = FSR_THRESHOLD;
static int16_t  fsr_release_trigger                    = 0;
static int16_t  fsr_reference_samples[FSR_REFERENCE_SAMPLE_COUNT];
static uint8_t  fsr_reference_sample_index             = 0;
static uint8_t  fsr_touch_consecutive_count            = 0;
static int8_t   fsr_pending_touch_threshold_adjustment = 0;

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
    if (!fsr_has_reference) {
        return;
    }

    fsr_touch_trigger = fsr_clamp_adc(
        (int32_t)fsr_reference + fsr_touch_threshold);
    fsr_release_trigger = fsr_clamp_adc(
        (int32_t)fsr_touch_trigger - FSR_RELEASE_THRESHOLD);
    if (fsr_release_trigger >= fsr_touch_trigger) {
        fsr_release_trigger = fsr_touch_trigger > 0 ? fsr_touch_trigger - 1 : 0;
    }
}

static int16_t fsr_reference_median(void) {
    int16_t sorted[FSR_REFERENCE_SAMPLE_COUNT];
    for (uint8_t i = 0; i < FSR_REFERENCE_SAMPLE_COUNT; i++) {
        sorted[i] = fsr_reference_samples[i];
    }

    for (uint8_t i = 1; i < FSR_REFERENCE_SAMPLE_COUNT; i++) {
        int16_t value = sorted[i];
        uint8_t j     = i;
        while (j > 0 && sorted[j - 1] > value) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = value;
    }

    uint8_t middle = FSR_REFERENCE_SAMPLE_COUNT / 2;
    if ((FSR_REFERENCE_SAMPLE_COUNT % 2) != 0) {
        return sorted[middle];
    }
    return (int16_t)(((int32_t)sorted[middle - 1] + sorted[middle]) / 2);
}

static void fsr_seed_reference(int16_t reading, const char *reason) {
    for (uint8_t i = 0; i < FSR_REFERENCE_SAMPLE_COUNT; i++) {
        fsr_reference_samples[i] = reading;
    }
    fsr_reference_sample_index  = 0;
    fsr_reference               = reading;
    fsr_has_reference           = true;
    fsr_touch_consecutive_count = 0;
    fsr_apply_touch_triggers();
    dprintf("FSR REFERENCE scan:%lu t_ms:%lu reset reason:%s reference:%d "
            "trigger:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)fsr_scan_time_ms,
            reason, fsr_reference, fsr_touch_trigger);
}

static void fsr_add_reference_sample(int16_t reading) {
    fsr_reference_samples[fsr_reference_sample_index] = reading;
    fsr_reference_sample_index++;
    if (fsr_reference_sample_index >= FSR_REFERENCE_SAMPLE_COUNT) {
        fsr_reference_sample_index = 0;
    }
    fsr_reference = fsr_reference_median();
    fsr_apply_touch_triggers();
}

static void fsr_log_status(const char *reason) {
    dprintf("FSR status scan:%lu t_ms:%lu [%s]\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            reason);
    dprintf("  reference:%s%d trigger:%d touched:%d layer_on:%d active:%d "
            "touch_threshold:%d\n",
            fsr_has_reference ? "" : "none/",
            fsr_has_reference ? fsr_reference : 0, fsr_touch_trigger,
            fsr_touched, fsr_mouse_layer_on(), fsr_active,
            fsr_touch_threshold);
    dprintf("  config reference_sample_count:%d threshold_step:%d "
            "threshold_combo_ms:%d scan_interval_ms:%d "
            "touch_consecutive_count:%d touch_timeout_seconds:%d "
            "mouse_layer:%d auto_mouse_bridge:%d\n",
            FSR_REFERENCE_SAMPLE_COUNT, FSR_DYNAMIC_THRESHOLD_STEP,
            FSR_DYNAMIC_THRESHOLD_COMBO_MS, FSR_SCAN_INTERVAL_MS,
            FSR_TOUCH_CONSECUTIVE_COUNT, FSR_TOUCH_TIMEOUT_SECONDS,
            fsr_mouse_layer(), fsr_auto_mouse_bridge_enabled());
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
    fsr_touched                 = false;
    fsr_touch_consecutive_count = 0;
    fsr_touch_timer             = 0;
}

static void fsr_request_manual_calibration(void) {
    if (fsr_touched || fsr_mouse_layer_on()) {
        dprintf("FSR CALIBRATION scan:%lu t_ms:%lu manual override releasing "
                "active touch\n",
                (unsigned long)fsr_scan_count,
                (unsigned long)timer_read32());
    }

    fsr_clear_touch_state();
    fsr_has_reference              = false;
    fsr_manual_calibration_pending = true;
    dprintf("FSR CALIBRATION scan:%lu t_ms:%lu requested; stay idle and do "
            "not touch until the next %dms sensor scan\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            FSR_SCAN_INTERVAL_MS);
}

static bool fsr_is_touch(int16_t reading) {
    return reading >= fsr_touch_trigger;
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
    dprintf("FSR threshold scan:%lu t_ms:%lu touch_threshold:%d->%d "
            "touch_trigger:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(),
            previous, fsr_touch_threshold, fsr_touch_trigger);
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
        dprintf("FSR %s scan:%lu t_ms:%lu reading:%d reference:%d trigger:%d "
                "touched:%d layer_on:%d active:%d touch_threshold:%d\n",
                fsr_touched ? "TOUCH" : "RELEASE",
                (unsigned long)fsr_scan_count,
                (unsigned long)fsr_scan_time_ms, reading, fsr_reference,
                fsr_touch_trigger, fsr_touched, fsr_mouse_layer_on(), fsr_active,
                fsr_touch_threshold);
        return;
    }

    dprintf("FSR scan:%lu t_ms:%lu reading:%d reference:%d trigger:%d "
            "touched:%d layer_on:%d active:%d touch_threshold:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)fsr_scan_time_ms,
            reading, fsr_reference, fsr_touch_trigger, fsr_touched,
            fsr_mouse_layer_on(), fsr_active, fsr_touch_threshold);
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
    dprintf("FSR enabled scan:%lu t_ms:%lu pin:%d mouse_layer:%d "
            "auto_mouse_bridge:%d side:%s reference_sample_count:%d\n",
            (unsigned long)fsr_scan_count, (unsigned long)timer_read32(), FSR_PIN,
            fsr_mouse_layer(), fsr_auto_mouse_bridge_enabled(),
            FSR_ON_LEFT_SIDE ? "left" : "right", FSR_REFERENCE_SAMPLE_COUNT);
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
                fsr_active                             = !fsr_active;
                fsr_pending_touch_threshold_adjustment = 0;
                fsr_manual_calibration_pending         = false;
                fsr_has_reference                      = false;
                fsr_clear_touch_state();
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
    fsr_scan_count++;
    fsr_scan_time_ms = timer_read32();

    if (fsr_manual_calibration_pending) {
        fsr_manual_calibration_pending = false;
        fsr_seed_reference(reading, "manual");
        dprintf("FSR CALIBRATION scan:%lu t_ms:%lu done mode:manual\n",
                (unsigned long)fsr_scan_count,
                (unsigned long)fsr_scan_time_ms);
        fsr_debug_timer = timer_read();
        fsr_debug_log(reading, false);
        return;
    }

    if (!fsr_has_reference) {
        fsr_seed_reference(reading, "connect");
        fsr_debug_timer = timer_read();
        fsr_debug_log(reading, false);
        return;
    }

    bool fsr_state_changed         = false;
    bool add_reference_sample      = false;

    if (!fsr_touched) {
        if (fsr_is_touch(reading)) {
            if (fsr_touch_consecutive_count < FSR_TOUCH_CONSECUTIVE_COUNT) {
                fsr_touch_consecutive_count++;
            }
            if (fsr_touch_consecutive_count >= FSR_TOUCH_CONSECUTIVE_COUNT) {
                fsr_touch_consecutive_count = 0;
                fsr_touched                 = true;
                fsr_touch_timer             = timer_read32();
                fsr_state_changed           = true;
            }
        } else {
            fsr_touch_consecutive_count = 0;
            add_reference_sample        = true;
        }
    } else if (fsr_is_release(reading)) {
        fsr_clear_touch_state();
        fsr_state_changed    = true;
        add_reference_sample = true;
    } else {
#    if FSR_TOUCH_TIMEOUT_SECONDS > 0
        uint32_t timeout_ms = (uint32_t)FSR_TOUCH_TIMEOUT_SECONDS * 1000UL;
        if (timer_elapsed32(fsr_touch_timer) >= timeout_ms) {
            dprintf("FSR WARNING scan:%lu t_ms:%lu touch_timeout:%ds; "
                    "resetting reference and forcing release\n",
                    (unsigned long)fsr_scan_count,
                    (unsigned long)fsr_scan_time_ms,
                    FSR_TOUCH_TIMEOUT_SECONDS);
            fsr_seed_reference(reading, "timeout");
            fsr_clear_touch_state();
            fsr_state_changed = true;
        }
#    endif
    }

    if (fsr_state_changed || fsr_debug_timer == 0 ||
        timer_elapsed(fsr_debug_timer) >= FSR_DEBUG_INTERVAL_MS) {
        fsr_debug_timer = timer_read();
        fsr_debug_log(reading, fsr_state_changed);
    }

    /* Update only after comparison and logging, so each reading is compared
     * against the previous samples and touch candidates freeze the reference. */
    if (add_reference_sample) {
        fsr_add_reference_sample(reading);
    }
#else
    /* Module linked but inactive until FSR_ENABLE is defined. */
#endif // FSR_ENABLE
}
