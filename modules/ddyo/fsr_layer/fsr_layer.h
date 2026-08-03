// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>

/**
 * Force-sensitive resistor touch detector with an optional QMK Auto Mouse bridge.
 *
 * In keymap.json:
 *     "ddyo/fsr_layer"
 *
 * In config.h:
 *     #define FSR_ENABLE
 *     #define FSR_MOUSE_LAYER LAYER_POINTER  // Optional QMK Auto Mouse bridge.
 *
 * The detector uses a trusted, rate-limited idle baseline. Release undershoot
 * is quarantined in recovery and cannot become the baseline. Slow or weak
 * touches are provisional: they must validate or release automatically within
 * a bounded timeout.
 *
 * Manual calibration overrides logical touch and seeds the reference from the
 * latest sensor reading. Stay idle and do not touch the trackball when using it.
 *
 * When FSR_MOUSE_LAYER and POINTING_DEVICE_AUTO_MOUSE_ENABLE are defined, the
 * module makes FSR touch the sole QMK Auto Mouse activation signal. PMW motion
 * is supporting evidence during recovery, but movement alone cannot activate.
 * Leave FSR_MOUSE_LAYER undefined to keep layer behavior custom and read
 * is_fsr_touched() instead.
 *
 * Keycodes:
 *     FSR_CAL            / FSRCAL  - run manual calibration
 *     FSR_THRESHOLD_DOWN / FSRTHDN - decrease the touch threshold delta
 *     FSR_THRESHOLD_UP   / FSRTHUP - increase the touch threshold delta
 *     FSR_TOG            / FSRTOG  - toggle FSR scanning
 *
 * Activate threshold down and up within FSR_DYNAMIC_THRESHOLD_COMBO_MS to print
 * status to the console and type the current threshold without changing it.
 *
 * Future: optional touch-strength calibration may learn a relative threshold
 * delta from an intentional touch. The current model uses a configured delta.
 *
 * The defaults below expose the replay-tuned detector parameters. Treat them as
 * initial hardware-validation values, not universal sensor constants.
 */

#ifndef FSR_PIN
#    define FSR_PIN GP26
#endif

/* ADC delta above the trusted baseline required by the fast touch path. */
#ifndef FSR_THRESHOLD
#    define FSR_THRESHOLD 130
#endif

/*
 * Hysteresis below the absolute touch trigger. The detector combines this with
 * FSR_RELEASE_MARGIN, peak drop, and confirmation duration.
 */
#ifndef FSR_RELEASE_THRESHOLD
#    define FSR_RELEASE_THRESHOLD FSR_THRESHOLD
#endif

#ifndef FSR_DYNAMIC_THRESHOLD_STEP
#    define FSR_DYNAMIC_THRESHOLD_STEP 10
#endif

#ifndef FSR_DYNAMIC_THRESHOLD_COMBO_MS
#    define FSR_DYNAMIC_THRESHOLD_COMBO_MS 100
#endif

#ifndef FSR_SCAN_INTERVAL_MS
#    define FSR_SCAN_INTERVAL_MS 20
#endif

#ifndef FSR_DEBUG_INTERVAL_MS
#    define FSR_DEBUG_INTERVAL_MS 200
#endif

#ifndef FSR_TOUCH_FAST_DURATION_MS
#    define FSR_TOUCH_FAST_DURATION_MS 30
#endif

#ifndef FSR_SHOCK_DELTA
#    define FSR_SHOCK_DELTA 100
#endif

#ifndef FSR_BASELINE_GATE
#    define FSR_BASELINE_GATE 80
#endif

#ifndef FSR_BASELINE_ALPHA_PER_MILLE
#    define FSR_BASELINE_ALPHA_PER_MILLE 100
#endif

/* Maximum trusted-baseline movement in ADC units per second. */
#ifndef FSR_BASELINE_UP_RATE
#    define FSR_BASELINE_UP_RATE 100
#endif

#ifndef FSR_BASELINE_DOWN_RATE
#    define FSR_BASELINE_DOWN_RATE 20
#endif

#ifndef FSR_SLOW_TOUCH_GUARD
#    define FSR_SLOW_TOUCH_GUARD 20
#endif

#ifndef FSR_SLOW_TOUCH_AREA
#    define FSR_SLOW_TOUCH_AREA 2500UL
#endif

#ifndef FSR_SLOW_TOUCH_LEAK_PER_MS
#    define FSR_SLOW_TOUCH_LEAK_PER_MS 5
#endif

#ifndef FSR_TOUCH_PEAK_DECAY_RATE
#    define FSR_TOUCH_PEAK_DECAY_RATE 100
#endif

#ifndef FSR_RELEASE_MARGIN
#    define FSR_RELEASE_MARGIN 40
#endif

#ifndef FSR_RELEASE_DROP
#    define FSR_RELEASE_DROP 260
#endif

#ifndef FSR_RELEASE_MOTION_MIN_EXCESS
#    define FSR_RELEASE_MOTION_MIN_EXCESS 40
#endif

#ifndef FSR_RELEASE_CONFIRM_MS
#    define FSR_RELEASE_CONFIRM_MS 180
#endif

#ifndef FSR_RECOVERY_MIN_MS
#    define FSR_RECOVERY_MIN_MS 100
#endif

#ifndef FSR_RECOVERY_PREDICTION_WINDOW_MS
#    define FSR_RECOVERY_PREDICTION_WINDOW_MS 120
#endif

#ifndef FSR_RECOVERY_MAX_SLOPE
#    define FSR_RECOVERY_MAX_SLOPE 1000
#endif

#ifndef FSR_RECOVERY_TRACK_GATE
#    define FSR_RECOVERY_TRACK_GATE 80
#endif

#ifndef FSR_RECOVERY_SAMPLE_INTERVAL_MS
#    define FSR_RECOVERY_SAMPLE_INTERVAL_MS 10
#endif

#ifndef FSR_RECOVERY_REARM_MIN_MS
#    define FSR_RECOVERY_REARM_MIN_MS 800
#endif

#ifndef FSR_RECOVERY_QUIET_WINDOW_MS
#    define FSR_RECOVERY_QUIET_WINDOW_MS 600
#endif

#ifndef FSR_RECOVERY_QUIET_RANGE
#    define FSR_RECOVERY_QUIET_RANGE 15
#endif

#ifndef FSR_RECOVERY_QUIET_SLOPE
#    define FSR_RECOVERY_QUIET_SLOPE 25
#endif

#ifndef FSR_RETOUCH_START_EXCESS
#    define FSR_RETOUCH_START_EXCESS 15
#endif

#ifndef FSR_RETOUCH_ANCHOR_START
#    define FSR_RETOUCH_ANCHOR_START 15
#endif

#ifndef FSR_RETOUCH_ANCHOR_MIN
#    define FSR_RETOUCH_ANCHOR_MIN 10
#endif

#ifndef FSR_RETOUCH_SLOW_GUARD
#    define FSR_RETOUCH_SLOW_GUARD 10
#endif

#ifndef FSR_RETOUCH_AREA
#    define FSR_RETOUCH_AREA 800UL
#endif

#ifndef FSR_RETOUCH_LEAK_PER_MS
#    define FSR_RETOUCH_LEAK_PER_MS 1
#endif

#ifndef FSR_RETOUCH_PENDING_TIMEOUT_MS
#    define FSR_RETOUCH_PENDING_TIMEOUT_MS 300
#endif

#ifndef FSR_RETOUCH_FAST_EXCESS
#    define FSR_RETOUCH_FAST_EXCESS 120
#endif

/* Normalized from 20 ADC per 20 ms to ADC units per second. */
#ifndef FSR_RETOUCH_FAST_RISE_RATE
#    define FSR_RETOUCH_FAST_RISE_RATE 1000
#endif

#ifndef FSR_RETOUCH_CONFIRM_MS
#    define FSR_RETOUCH_CONFIRM_MS 30
#endif

#ifndef FSR_PROVISIONAL_GUARD
#    define FSR_PROVISIONAL_GUARD 10
#endif

#ifndef FSR_PROVISIONAL_STRONG_EXCESS
#    define FSR_PROVISIONAL_STRONG_EXCESS 50
#endif

#ifndef FSR_PROVISIONAL_AREA
#    define FSR_PROVISIONAL_AREA 2600UL
#endif

#ifndef FSR_PROVISIONAL_LEAK_PER_MS
#    define FSR_PROVISIONAL_LEAK_PER_MS 1
#endif

#ifndef FSR_PROVISIONAL_CANCEL_EXCESS
#    define FSR_PROVISIONAL_CANCEL_EXCESS 10
#endif

#ifndef FSR_PROVISIONAL_CANCEL_MS
#    define FSR_PROVISIONAL_CANCEL_MS 60
#endif

#ifndef FSR_PROVISIONAL_TIMEOUT_MS
#    define FSR_PROVISIONAL_TIMEOUT_MS 300
#endif

/* Accumulated abs(x) + abs(y). Set to 0 to disable movement assistance. */
#ifndef FSR_MOTION_THRESHOLD
#    define FSR_MOTION_THRESHOLD 3
#endif

#ifndef FSR_MOTION_ACCUMULATION_MS
#    define FSR_MOTION_ACCUMULATION_MS 80
#endif

#ifndef FSR_MOTION_WINDOW_MS
#    define FSR_MOTION_WINDOW_MS 80
#endif

/*
 * Recover a stuck touch by resetting its reference, then releasing.
 * Set to 0 or lower to disable. Keeping this recovery enabled is highly
 * recommended.
 */
#ifndef FSR_TOUCH_TIMEOUT_SECONDS
#    define FSR_TOUCH_TIMEOUT_SECONDS 60
#endif

/* Which physical half the FSR is soldered to. */
#ifndef FSR_ON_LEFT_SIDE
#    define FSR_ON_LEFT_SIDE 0
#endif

#if FSR_SCAN_INTERVAL_MS < 1
#    error "FSR_SCAN_INTERVAL_MS must be at least 1"
#endif

#if FSR_TOUCH_FAST_DURATION_MS < 1 || FSR_RELEASE_CONFIRM_MS < 1
#    error "FSR detector confirmation durations must be at least 1 ms"
#endif

/* Confirmed sensor state for custom integrations when FSR_MOUSE_LAYER is absent. */
bool is_fsr_touched(void);
