# FSR Sentinel successor lab

Offline, standard-library-only Python tools that Codex used (2026-08-06) to
search and score Sentinel **v2** / **v3** candidates before those algorithms
were ported into firmware. Outputs were written under the ignored recordings
tree at `analysis/sentinel-successors/`.

This is **not** the Atlas clean-slate search (that lives beside the
`2026-08-07-scan-215949` recording). Keep this lab if you want to re-tune or
re-score v2/v3 offline against normalized GP26 + GP28-label captures. It is
still usable for that analysis path.

Run from the repository root:

```sh
python3 tools/fsr-sentinel-lab/analyze_signal.py
```

The GP28 witness is used only to construct labels. Candidate detectors consume
the main GP26 reading and, for v3 only, accumulated trackball motion.
