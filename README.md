# Dan's QMK Userspace

External QMK userspace for Dan's keyboards.

## Keymaps

- `sofle/rev1:ddyo`
- `bastardkb/charybdis/4x6/splinktegrated_rev1:ddyo`

## Charybdis changes

The `ddyo` keymap adapts an older Elite-C Charybdis shield to a Sea-Picro/Splinky RP2040 controller:

- When changing `keyboards/bastardkb/charybdis/4x6/keymaps/ddyo/keymap.c`, ask whether matching changes should also be made in the Argos keymap.
- Custom left/right matrix maps use the bottom GP12-GP16 pins, freeing GP26 for the optional FSR and GP21 for trackball CS.
- Handedness on GP27 and USB VBUS detection on GP19.
- The optional GP26 FSR has background calibration, a configurable touch threshold, and console diagnostics.
- Elite-C pin names map to the RP2040 controller so the old shield wiring still works.
- Auto Mouse, precision, drag-scroll, and DPI state come from BastardKB's pointing-device module.

## Modules

Pinned as Git submodules:

- [`modules/bastardkb`](https://github.com/dan-dr/qmk_modules), containing BastardKB's Argos and pointing-device modules plus Dan's external VIA dispatch guard
- `modules/ddyo/fsr_layer`, optional calibrated FSR touch input with a QMK Auto Mouse bridge
- [`srwi/keypeek_layer_notify`](https://github.com/srwi/qmk-modules/tree/master/keypeek_layer_notify)

## FSR layer

The FSR is sampled every `FSR_SCAN_INTERVAL_MS` and treats
`FSR_THRESHOLD` as a delta from its calibrated untouched baseline. Touch begins
after `FSR_TOUCH_CONSECUTIVE_COUNT` consecutive scans above
`baseline + threshold`. With the defaults, two scans at 20 ms add about 20 ms
of confirmation after the first crossing. Release begins at or below the touch
threshold minus `FSR_RELEASE_THRESHOLD`, which defaults to the configured
`FSR_THRESHOLD`. The current model assumes the ADC value rises under touch,
matching this hardware.

The first sensor reading performs an immediate calibration and establishes the
baseline. Only then does the normal automatic-calibration interval begin.

With `FSR_AUTO_CALIBRATE`, the module waits for
`FSR_CALIBRATE_INTERVAL_MS` of inactivity, takes
`FSR_CALIBRATE_SAMPLE_COUNT` background samples, and uses their median as the
baseline. Touch detection always uses the raw reading. A touch cancels
automatic calibration and restarts the inactivity timer; background
calibration never samples while touched or while its layer remains active. The
interval restarts when QMK Auto Mouse releases its layer, so the first
post-release batch starts only after the full interval.
Calibration is accepted only when the batch range stays within
`FSR_CALIBRATE_MAX_RANGE`, confirming that the untouched signal was stable.

`FSR_CAL` is an explicit recovery action. It releases any logical touch,
schedules a manual calibration using the same quiet delay, sample count, and
stability check, and suppresses FSR reactivation until it finishes. It runs
even if FSR or its Auto Mouse layer was active. Stay idle and do not touch the
trackball until it finishes. Touch-strength calibration is intentionally not
used; a future version may learn the threshold delta from an intentional touch.

If a touch remains active for `FSR_TOUCH_TIMEOUT_SECONDS`, the module prints a
warning, takes an emergency median while activated, calibrates that stuck value
as the baseline, and releases FSR activation. QMK then applies its normal Auto
Mouse timeout. Set the timeout to 0 or lower to disable this recovery, although
keeping it enabled is highly recommended.

- `FSR_THRESHOLD_DOWN` / `FSRTHDN`: decrease the runtime threshold by
  `FSR_DYNAMIC_THRESHOLD_STEP`
- `FSR_THRESHOLD_UP` / `FSRTHUP`: increase the runtime threshold by
  `FSR_DYNAMIC_THRESHOLD_STEP`
- Activate threshold down and up within `FSR_DYNAMIC_THRESHOLD_COMBO_MS` to print
  status and type the current threshold without changing it
- `FSR_TOG` / `FSRTOG`: toggle FSR scanning

Runtime threshold changes are not persisted and return to `FSR_THRESHOLD` when
the keyboard restarts.

With `FSR_MOUSE_LAYER` defined, confirmed FSR touch is the sole activation
signal for QMK Auto Mouse. Trackball movement is ignored for layer activation.
QMK keeps the layer active while the FSR remains touched, lets configured mouse
keys keep it active afterward, and then removes it after `AUTO_MOUSE_TIME` or
an eligible normal key. The current keymap uses 200 ms. The FSR module does
not call `layer_on()` or `layer_off()` itself.

Leave `FSR_MOUSE_LAYER` undefined to disable the bridge and use
`is_fsr_touched()` for custom behavior. On a split keyboard, that state is not
currently transported from the sensor half to the master; this keymap assumes
the right sensor half is the master.

## Flash

```nu
git submodule update --init --recursive
qmk flash -kb sofle/rev1 -km ddyo
qmk flash # guarded Charybdis backup + both halves + restore
```

The Charybdis flash task waits for the normal right/trackball half, saves and
commits an Argos-compatible JSON backup, flashes the right half and then the
left half, then waits for the right half again to restore and verify Argos. A
failed backup or commit aborts before QMK runs, and the task does not finish
until restoration succeeds.

```nu
qmk flash            # backup, flash both halves, restore, verify
mise run flash       # alias: mise run qf
mise run flash-right # alias: mise run qfr
mise run flash-left  # alias: mise run qfl
mise run backup      # alias: mise run qb
```

The current backup is kept beside the keymap at
`keyboards/bastardkb/charybdis/4x6/keymaps/ddyo/argos.json`. Every successful
changed backup commits only that file as `chore: update Argos backup`; unchanged
backups do not create empty commits. Unrelated staged and working-tree changes
are left untouched. A custom `--output` must already be tracked inside this
repository so the same safety guarantee applies. Close Argos and KeyPeek if
another app consumes the Raw HID replies during backup. Use
`./bin/flash-charybdis --no-backup` only as an explicit emergency bypass.

Mise prepends a repository guard for `qmk`. In this userspace, `qmk flash` and an
explicit Charybdis `qmk flash -kb ... -km ddyo` both route to the backup-first
wrapper. Normal QMK commands and flashes for other keyboards pass through. The
wrapper applies a scoped bypass only after the Argos export succeeds. It starts
each compile without an input prompt and checks USB/HID state while waiting for
the required half. Physical-half detection belongs to the `ddyo` keymap, not
the Argos module. It uses VIA's custom-get-value request `08 00 DD` and returns
`1` for right or `0` for left at response offset 3. `argosctl` uses that keymap
response for the wrapper's `--require-right-half` backup and restore guards.
