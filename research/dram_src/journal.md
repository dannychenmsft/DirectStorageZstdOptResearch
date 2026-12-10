# DRAM-source fetch/prefetch research journal (RX 9070 XT)

Each entry is written by the Evaluator (`tools/eval.py`). The objective, metric and penalty profile are in
`brief.md`.

## Setup (2026-12-09)
- Branch `research/9070xt-dram-src`, based on `development` 462aaa8.
- Demo flags added:
  - `--src-upload`: the shaders read the CPU-written UPLOAD heap directly.
  - `--src-l0`: CUSTOM L0 source.
  - `--no-stable-pwr`, `--pad-mb N`: noise diagnostics.
  - Session per-pass CSV through `zstdgpu_GetSessionPerRequestContext`.
- **Noise root cause.** With `SetStablePowerState(TRUE)`, eight identical processes ranged from 1048 to
  1223 ms. With `--no-stable-pwr` they ranged from 758 to 790 ms, and every pass was about 35% faster.
  VRAM pre-padding (0/64/1000 MB) had no deterministic effect, so allocation placement is ruled out.
  The harness always uses `--no-stable-pwr`.
- **Null A/A** (6 sessions × 2 runs, about 35 s): +0.36% ±0.37% (Z 0.97). A 4-session upload+vram A/A
  gave Z −0.6/−0.9.
- **Penalty at real clocks**: UPLOAD +9.8%, L0 +9.0% over VRAM (6 processes each). The per-pass split is
  in `brief.md`.
