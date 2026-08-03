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
- The optional GP26 FSR has a trusted adaptive baseline, recovery state machine, configurable touch threshold, and console diagnostics.
- Elite-C pin names map to the RP2040 controller so the old shield wiring still works.
- Auto Mouse, precision, drag-scroll, and DPI state come from BastardKB's pointing-device module.

## Modules

Pinned as Git submodules:

- [`modules/bastardkb`](https://github.com/dan-dr/qmk_modules), containing BastardKB's Argos and pointing-device modules plus Dan's external VIA dispatch guard
- `modules/ddyo/fsr_layer`, optional adaptive FSR touch input with a QMK Auto Mouse bridge
- [`srwi/keypeek_layer_notify`](https://github.com/srwi/qmk-modules/tree/master/keypeek_layer_notify)

## FSR layer

The FSR is sampled every `FSR_SCAN_INTERVAL_MS`; this keymap uses 1 ms and logs
every 20 ms plus state transitions. Durations and accumulated evidence use
elapsed milliseconds, so changing the scan interval does not silently change a
30 ms confirmation into a sample-count delay. A median-of-three input filter
removes isolated ADC impulses. Debug rows include filtered ADC, detector state,
recovery prediction, and signed PMW `x/y` accumulated since the previous row.

The detector keeps a rate-limited trusted idle baseline. It may follow slow
drift only in `idle`; it is frozen throughout touch, release, and recovery. The
first sensor reading seeds the baseline immediately. The current hardware's ADC
value rises under touch.

The detector states are:

- `idle`: fast threshold and accumulated slow-touch evidence are active.
- `touched`: the trusted baseline is frozen.
- `releasing`: a peak-relative low excursion must remain valid for
  `FSR_RELEASE_CONFIRM_MS`; trackball motion with positive FSR pressure can
  reject the candidate.
- `recovery`: release undershoot is quarantined. A short-window linear
  prediction follows the untouched rebound without changing the trusted
  baseline.
- `provisional`: a weak or slow touch activates temporarily, but must validate
  or cancel within `FSR_PROVISIONAL_TIMEOUT_MS`. It cannot create an indefinite
  stuck activation.

Recovery re-arms ordinary idle baseline tracking only after
`FSR_RECOVERY_REARM_MIN_MS` and a full quiet window. A re-touch can activate
before recovery completes through strong FSR evidence or accumulated FSR
evidence assisted by recent PMW movement. Movement alone never activates.

`FSR_THRESHOLD` is the fast touch delta above the trusted baseline.
`FSR_RELEASE_THRESHOLD` remains a separate hysteresis value and defaults to
`FSR_THRESHOLD`. Release also uses `FSR_RELEASE_MARGIN`, peak drop, and the
confirmation duration. The checked-in values came from one synchronized
20 ms capture and are initial hardware-validation parameters, not universal FSR
constants.

`FSR_CAL` is an explicit recovery action. It releases any logical touch and
seeds the baseline from the latest sensor reading, even when FSR or its Auto
Mouse layer was active. Stay idle and do not touch the trackball when using it.
Touch-strength calibration is intentionally not used; a future version may
learn the threshold delta from an intentional touch.

If a touch remains active for `FSR_TOUCH_TIMEOUT_SECONDS`, the module prints a
warning, resets the reference from the current reading, and forces an FSR
release. QMK then applies its normal Auto Mouse timeout. Set the timeout to 0 or
lower to disable this recovery, although keeping it enabled is highly
recommended.

- `FSR_THRESHOLD_DOWN` / `FSRTHDN`: decrease the runtime threshold by
  `FSR_DYNAMIC_THRESHOLD_STEP`
- `FSR_THRESHOLD_UP` / `FSRTHUP`: increase the runtime threshold by
  `FSR_DYNAMIC_THRESHOLD_STEP`
- Activate threshold down and up within `FSR_DYNAMIC_THRESHOLD_COMBO_MS` to print
  status and type the current threshold without changing it
- `FSR_TOG` / `FSRTOG`: toggle FSR scanning

Runtime threshold changes are not persisted and return to `FSR_THRESHOLD` when
the keyboard restarts.

With `FSR_MOUSE_LAYER` defined, computed FSR touch is the sole activation signal
for QMK Auto Mouse. The module observes pointing reports before Auto Mouse
debounce, but uses movement only as supporting recovery evidence. QMK keeps the
layer active while the FSR remains touched, lets configured mouse keys keep it
active afterward, and then removes it after `AUTO_MOUSE_TIME` or an eligible
normal key. The current keymap uses a 200 ms hold and 5 ms Auto Mouse debounce.
The FSR module does not call `layer_on()` or `layer_off()` itself.

Leave `FSR_MOUSE_LAYER` undefined to disable the bridge and use
`is_fsr_touched()` for custom behavior. On a split keyboard, that state is not
currently transported from the sensor half to the master; this keymap assumes
the right sensor half is the master.

For a synchronized Borumi recording, run `mise run capture-fsr`. Once QMK
Console connects, start Borumi with the iPhone feed, terminal, and system audio,
then press Enter. The command shows and saves each fresh console line with a
Mac `host_ms` prefix, while the firmware includes its `scan` counter and
`t_ms`. Distinct start and end tone patterns accompany matching `SYNC` lines.
The visible `SYNC` line and its `host_ms` are the authoritative alignment
anchor. Each individual sound also gets a `SYNC_BEEP` line with its host launch
time, making every beep visible in the terminal, raw log, and `sync-events.csv`.
Press Ctrl-C once to record the end marker and finish cleanly. Captures are
written below `fsr-recordings/<date>-video-run<n>/`.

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
