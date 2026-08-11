# FSR console normalizer

Parses QMK console FSR lines into `samples.csv` for analysis and replay.

Handles three console shapes:

1. Legacy rolling-reference (`FSR scan:… reading:… reference:… trigger:…`)
2. Mid-era edge detector (`filtered` / `rise` / `drop` / `state`)
3. Current Sentinel (`FSR SCAN … r:… f:… touch:… state:…`)

Unknown or absent fields are left blank. Touch/release edges are taken from
explicit `TOUCH`/`RELEASE` tokens when present, otherwise inferred from
`touched` 0→1 / 1→0 transitions.

```sh
# Recording directory (picks console.timestamped.log or console.log)
python3 tools/fsr-normalize/normalize.py fsr-recordings/2026-08-06-scan-161857

# Explicit file + fsr-replay-compatible CSV
python3 tools/fsr-normalize/normalize.py path/to/console.log --replay

python3 -m unittest discover -s tools/fsr-normalize -p 'test_*.py'
```

Outputs next to the log (or `--output-dir`):

- `samples.csv` — analysis schema (`scan`, `t_ms`, `reading`, plus optional fields)
- `events.csv` — inferred or logged touch/release edges
- `replay-samples.csv` — only with `--replay`; minimal `tools/fsr-replay` input
