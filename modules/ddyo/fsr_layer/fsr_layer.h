// Copyright 2026 ddyo
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>

/**
 * Baseline-free FSR edge detector with an optional QMK Auto Mouse bridge.
 *
 * The detector samples at 1 ms, median-filters three raw readings, and detects
 * event-local upward and downward edges. An idle negative shock enters recovery
 * before its positive rebound can be mistaken for touch. Touch and release are
 * provisional until their short validation intervals complete.
 *
 * Recovery keeps scanning during QMK's Auto Mouse hold. Re-touch requires both
 * a new positive FSR edge and recent pointer motion. Ordinary idle detection is
 * rearmed only after a quiet ADC window. There is deliberately no slow-touch
 * path: extremely gradual contacts may be missed.
 *
 * When FSR_MOUSE_LAYER and POINTING_DEVICE_AUTO_MOUSE_ENABLE are defined,
 * confirmed FSR touch is the Auto Mouse activation signal. Leave
 * FSR_MOUSE_LAYER undefined to keep layer behavior custom and read
 * is_fsr_touched() instead.
 *
 * Keycodes:
 *     FSR_CAL            / FSRCAL  - reset the detector and force release
 *     FSR_THRESHOLD_DOWN / FSRTHDN - decrease the runtime touch-jump threshold
 *     FSR_THRESHOLD_UP   / FSRTHUP - increase the runtime touch-jump threshold
 *     FSR_TOG            / FSRTOG  - toggle FSR scanning
 *
 * Activate threshold down and up within FSR_DYNAMIC_THRESHOLD_COMBO_MS to print
 * status to the console and type the current touch-jump threshold.
 */

#ifndef FSR_PIN
#    define FSR_PIN GP26
#endif

#ifndef FSR_TOUCH_JUMP
#    define FSR_TOUCH_JUMP 30
#endif

#ifndef FSR_TOUCH_JUMP_WINDOW_MS
#    define FSR_TOUCH_JUMP_WINDOW_MS 5
#endif

#ifndef FSR_TOUCH_HOLD_DELTA
#    define FSR_TOUCH_HOLD_DELTA 15
#endif

#ifndef FSR_TOUCH_VALIDATE_MS
#    define FSR_TOUCH_VALIDATE_MS 20
#endif

#ifndef FSR_PROVISIONAL_TIMEOUT_MS
#    define FSR_PROVISIONAL_TIMEOUT_MS 150
#endif

#ifndef FSR_RELEASE_DROP
#    define FSR_RELEASE_DROP 50
#endif

#ifndef FSR_RELEASE_DROP_WINDOW_MS
#    define FSR_RELEASE_DROP_WINDOW_MS 5
#endif

#ifndef FSR_RELEASE_CONFIRM_MS
#    define FSR_RELEASE_CONFIRM_MS 60
#endif

#ifndef FSR_IDLE_SHOCK_DROP
#    define FSR_IDLE_SHOCK_DROP 50
#endif

#ifndef FSR_RECOVERY_MIN_MS
#    define FSR_RECOVERY_MIN_MS 150
#endif

#ifndef FSR_RECOVERY_QUIET_WINDOW_MS
#    define FSR_RECOVERY_QUIET_WINDOW_MS 50
#endif

#ifndef FSR_RECOVERY_QUIET_RANGE
#    define FSR_RECOVERY_QUIET_RANGE 10
#endif

#ifndef FSR_RETOUCH_JUMP
#    define FSR_RETOUCH_JUMP 15
#endif

/* Accumulated abs(x) + abs(y). Set to 0 to disable recovery re-touch assist. */
#ifndef FSR_RETOUCH_MOTION_ENERGY
#    define FSR_RETOUCH_MOTION_ENERGY 1
#endif

#ifndef FSR_RETOUCH_MOTION_ACCUMULATION_MS
#    define FSR_RETOUCH_MOTION_ACCUMULATION_MS 20
#endif

#ifndef FSR_RETOUCH_MOTION_WINDOW_MS
#    define FSR_RETOUCH_MOTION_WINDOW_MS 80
#endif

#ifndef FSR_DYNAMIC_THRESHOLD_STEP
#    define FSR_DYNAMIC_THRESHOLD_STEP 10
#endif

#ifndef FSR_DYNAMIC_THRESHOLD_COMBO_MS
#    define FSR_DYNAMIC_THRESHOLD_COMBO_MS 100
#endif

#ifndef FSR_SCAN_INTERVAL_MS
#    define FSR_SCAN_INTERVAL_MS 1
#endif

#ifndef FSR_DEBUG_INTERVAL_MS
#    define FSR_DEBUG_INTERVAL_MS 200
#endif

/*
 * Emergency recovery for an indefinitely held logical touch. Set to 0 or lower
 * to disable. Keeping this recovery enabled is highly recommended.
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

#if FSR_TOUCH_JUMP_WINDOW_MS < 1 || FSR_RELEASE_DROP_WINDOW_MS < 1
#    error "FSR edge windows must be at least 1 ms"
#endif

#if FSR_TOUCH_VALIDATE_MS < 1 || FSR_RELEASE_CONFIRM_MS < 1
#    error "FSR confirmation durations must be at least 1 ms"
#endif

/* Confirmed sensor state for custom integrations when FSR_MOUSE_LAYER is absent. */
bool is_fsr_touched(void);
