/**
 * Copyright 2021 Charly Delay <charly@codesink.dev> (@0xcharly)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#pragma once

#include "layers.h"

#ifdef VIA_ENABLE
/* VIA configuration. Argos post_config.h raises this to 8. */
#    define DYNAMIC_KEYMAP_LAYER_COUNT 8
#endif // VIA_ENABLE

/* Let the keymap share via_command_kb between Argos and KeyPeek. */
#define KEYPEEK_DISABLE_RAW_HID_HANDLER
#define ARGOS_DISABLE_VIA_COMMAND_KB

/* Tap-hold behavior. */
#define SPECULATIVE_HOLD
#define FLOW_TAP_TERM 150

/* Select Word: Mac hotkeys (⌘/⌥ word motion). */
#define SELECT_WORD_OS_MAC

/* Cyclotab: macOS app switcher + window cycle. */
#define CYCLOTAB_KEYS LCMD(KC_TAB), LCMD(KC_GRAVE)

/* Layer lock idle release. */
#define LAYER_LOCK_IDLE_TIMEOUT 60000

/* Charybdis-specific features. */

/*
 * Custom matrix wiring (Sea-Picro / Splinky bottom pins GP12–GP16).
 *
 * Stock Charybdis pins used the ADC GPIOs:
 *   rows { GP29, GP26, GP5, GP4, GP9 }
 *   cols { GP27, GP28, GP21, GP6, GP7, GP8 }
 * Those were moved onto GP12–GP16 so GP26 is free for the FSR, and so
 * GP21 can be used as the trackball CS (stock CS was GP16).
 *
 * Left and right maps differ: the trackball half (right) keeps CS on GP21,
 * so col2 lands on GP12 there while the left uses GP16 for col2.
 *
 */
#undef MATRIX_ROW_PINS
#define MATRIX_ROW_PINS \
  {GP15, GP12, GP5, GP4, GP9}

#undef MATRIX_COL_PINS
#define MATRIX_COL_PINS \
  {GP13, GP14, GP16, GP6, GP7, GP8}

#define MATRIX_ROW_PINS_RIGHT \
  {GP13, GP16, GP5, GP4, GP9}

#define MATRIX_COL_PINS_RIGHT \
  {GP15, GP14, GP12, GP6, GP7, GP8}

/* Use the adapter's handedness pin instead of a fixed master side. */
#undef MASTER_RIGHT
#undef SPLIT_HAND_PIN
#define SPLIT_HAND_PIN GP27
#define SPLIT_HAND_PIN_LOW_IS_LEFT

#undef POINTING_DEVICE_CS_PIN
#define POINTING_DEVICE_CS_PIN GP21

/* Native PMW3360 motion/burst diagnostics in QMK Console. */
/* PMW3360 motion lines flood the console; FSR rows already carry motion_x/y. */
// #define POINTING_DEVICE_DEBUG

/* The pointing-device module owns Auto Mouse state and persistence. */
#ifdef AUTO_MOUSE_DEFAULT_LAYER
#    undef AUTO_MOUSE_DEFAULT_LAYER
#endif
#define AUTO_MOUSE_DEFAULT_LAYER 3
#define AUTO_MOUSE_TIME 300
#define AUTO_MOUSE_THRESHOLD 5
#define AUTO_MOUSE_DEBOUNCE 5

#undef USB_VBUS_PIN
#define USB_VBUS_PIN GP19

#undef RP2040_BOOTLOADER_DOUBLE_TAP_RESET_TIMEOUT
#define RP2040_BOOTLOADER_DOUBLE_TAP_RESET_TIMEOUT 1000U

// #define EE_HANDS // not working well, also not recommended to connect the non trackball half

#define BOTH_SHIFTS_TURNS_ON_CAPS_WORD
#define DOUBLE_TAP_SHIFT_TURNS_ON_CAPS_WORD

#undef ROTATIONAL_TRANSFORM_ANGLE
#define ROTATIONAL_TRANSFORM_ANGLE -85

/* FSR touch input for QMK Auto Mouse (see modules/ddyo/fsr_layer).
 * Disable when the sensor is unwired - GP26 floats high without it and
 * can stall boot. */
#define FSR_ENABLE
/* Comment out to use is_fsr_touched() in a custom integration. */
#define FSR_MOUSE_LAYER LAYER_POINTER
#define FSR_PIN GP26
/*
 * Optional GP28 thumb witness (FSR400). Logged only; never drives touch.
 * Leave FSR_WITNESS_ENABLE undefined to free GP28 and omit p28 from logs.
 */
// #define FSR_WITNESS_ENABLE
#ifdef FSR_WITNESS_ENABLE
#    define FSR_THUMB_PIN GP28
#    define FSR_THUMB_TOUCH_THRESHOLD 100
#endif
#define FSR_SCAN_INTERVAL_MS 1
/* Compact CSV every scan: scan,t_ms,r,touch,mx,my[,p28] — no RAM batching. */
#define FSR_DEBUG_COMPACT
#define FSR_DEBUG_INTERVAL_MS 1
/* Sentinel must stay on ~20 ms steps — 1 ms breaks CUSUM via integer /20. */
#define FSR_SENTINEL_SHADOW_INTERVAL_MS 20
/* Set to 0 or lower to disable. Keeping this recovery is highly recommended. */
#define FSR_TOUCH_TIMEOUT_SECONDS 60

/*
 * Future gesture plan only. Recognition and custom keycodes
 * FSR_CLICK, FSR_DOUBLE_CLICK, and FSR_HARD_TOUCH are not implemented.
 */
// #define FSR_CLICK_MAX_DURATION_MS 250
// #define FSR_DOUBLE_CLICK_TERM_MS 250
// #define FSR_HARD_TOUCH_THRESHOLD 500
// #define FSR_HARD_TOUCH_DURATION_MS 40

#undef ADC_RESOLUTION
#define ADC_RESOLUTION ADC_CFGR1_RES_12BIT

#undef SPLIT_MAX_CONNECTION_ERRORS
#define SPLIT_MAX_CONNECTION_ERRORS 0

/* Hebrew prefix finalize: HE_FINALIZE arms, next כ/פ/צ within this window → ך/ף/ץ. */
#define HE_FINALIZE_TIMEOUT 500
