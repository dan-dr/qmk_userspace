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
 *     #define FSR_AUTO_CALIBRATE
 *     #define FSR_MOUSE_LAYER LAYER_POINTER  // Optional QMK Auto Mouse bridge.
 *
 * Automatic calibration waits for FSR_CALIBRATE_INTERVAL_MS of inactivity,
 * then takes FSR_CALIBRATE_SAMPLE_COUNT background samples and uses their
 * median as the baseline. Calibration never filters or blocks touch detection,
 * never samples while touched, and is canceled by a touch.
 *
 * Manual calibration uses the same quiet delay and sample batch. It overrides
 * logical touch and suppresses reactivation until calibration completes. Stay
 * idle and do not touch the trackball until it completes.
 *
 * When FSR_MOUSE_LAYER and POINTING_DEVICE_AUTO_MOUSE_ENABLE are defined, the
 * module makes confirmed FSR touch the sole QMK Auto Mouse activation signal.
 * Pointing reports are ignored for activation. Leave FSR_MOUSE_LAYER undefined
 * to keep layer behavior custom and read is_fsr_touched() instead.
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
 * Optional overrides:
 *     FSR_PIN, FSR_THRESHOLD, FSR_RELEASE_THRESHOLD,
 *     FSR_DYNAMIC_THRESHOLD_STEP, FSR_DYNAMIC_THRESHOLD_COMBO_MS,
 *     FSR_SCAN_INTERVAL_MS, FSR_TOUCH_CONSECUTIVE_COUNT,
 *     FSR_DEBUG_INTERVAL_MS,
 *     FSR_CALIBRATE_INTERVAL_MS,
 *     FSR_CALIBRATE_SAMPLE_COUNT, FSR_CALIBRATE_MAX_RANGE,
 *     FSR_TOUCH_TIMEOUT_SECONDS, FSR_ON_LEFT_SIDE
 */

#ifndef FSR_PIN
#    define FSR_PIN GP26
#endif

/* ADC delta above the calibrated baseline required to detect touch. */
#ifndef FSR_THRESHOLD
#    define FSR_THRESHOLD 150
#endif

/*
 * ADC delta below the absolute touch trigger required to release.
 * Defaults to the configured FSR_THRESHOLD.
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

/*
 * Consecutive above-threshold scans required to confirm a touch. This adds
 * approximately (count - 1) * FSR_SCAN_INTERVAL_MS of confirmation delay.
 * For example, count 2 with a 20 ms scan interval adds about 20 ms.
 */
#ifndef FSR_TOUCH_CONSECUTIVE_COUNT
#    define FSR_TOUCH_CONSECUTIVE_COUNT 2
#endif

#ifndef FSR_DEBUG_INTERVAL_MS
#    define FSR_DEBUG_INTERVAL_MS 200
#endif

#ifndef FSR_CALIBRATE_INTERVAL_MS
#    define FSR_CALIBRATE_INTERVAL_MS 3000
#endif

#ifndef FSR_CALIBRATE_SAMPLE_COUNT
#    define FSR_CALIBRATE_SAMPLE_COUNT 10
#endif

/* Maximum ADC range accepted as stable automatic or manual calibration. */
#ifndef FSR_CALIBRATE_MAX_RANGE
#    define FSR_CALIBRATE_MAX_RANGE 100
#endif

/*
 * Recover a stuck touch by calibrating its current value, then releasing.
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

#if FSR_CALIBRATE_SAMPLE_COUNT < 1 || FSR_CALIBRATE_SAMPLE_COUNT > 32
#    error "FSR_CALIBRATE_SAMPLE_COUNT must be between 1 and 32"
#endif

#if FSR_TOUCH_CONSECUTIVE_COUNT < 1 || FSR_TOUCH_CONSECUTIVE_COUNT > 255
#    error "FSR_TOUCH_CONSECUTIVE_COUNT must be between 1 and 255"
#endif

/* Confirmed sensor state for custom integrations when FSR_MOUSE_LAYER is absent. */
bool is_fsr_touched(void);
