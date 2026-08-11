# FSR replay harness

Replays captured 20 ms ADC scans without changing or flashing firmware.

The `current` detector models the rolling-reference decision logic and is the
golden parser check. On the synchronized capture, it must reproduce all 25 touch
and 24 release transitions and every touched state. Reference/trigger differences
remain diagnostic because the captured log timing does not expose every internal
reference-window update.

The `shock` detector is an experimental five-state candidate: unarmed, idle,
touched, recovery, and recovery tail. Its constants are starting points for
offline evaluation, not production tuning.

```sh
python3 tools/fsr-replay/replay.py \
  fsr-recordings/2026-08-02-video-run1 \
  --detector current

python3 tools/fsr-replay/replay.py \
  fsr-recordings/2026-08-02-video-run1 \
  --detector shock \
  --labels tools/fsr-replay/labels.csv \
  --output fsr-recordings/2026-08-02-video-run1/replay-shock.csv

python3 -m unittest discover -s tools/fsr-replay -p 'test_*.py'
```

Replay time uses scan order at the configured 20 ms cadence. Host timestamps
remain in output for diagnostics but are too bursty to drive detector timers.
