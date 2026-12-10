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

## exp-1-seqwarm64-v1 — SingleStream FSE: wave-wide 64B-stride L2 warm of the sequence bitstream before lane 0 walk  [REJECT]

- time 2026-12-09T18:26:33, explorer `exp-1`, class `warm`, stage `sequences`, on best `640ce75`
- hypothesis: Lane 0 walks the sequence bitstream backward with scalar demand loads; each new 64B line is a dependent, fully exposed PCIe/DRAM round trip (~segment/64 serial misses per block). If all 32 lanes first touch one dword per 64B of the segment in one parallel burst (8 unrolled loads per lane per iteration, end-first), the lines land in L2 after ~1 round trip (ceil(lines/256) for big segments), and the serial walk then hits L2, removing most exposed latency in Decompress Sequences.
- verdict: **REJECT** — UPLOAD +0.35% Z 0.7 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 817.0 | 814.0 | +0.35% | 0.49% | 0.7 |
| UPLOAD Stage 2 | 775.1 | 772.2 | +0.36% | 0.51% | 0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 345.3 | 345.5 | -0.06% | 0.37% | -0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 322.6 | 321.1 | +0.43% | 0.71% | 0.6 |
| UPLOAD Stage 2 :: Decompress Literals | 71.5 | 70.4 | +1.42% | 2.00% | 0.7 |
| UPLOAD Stage 1 | 22.0 | 22.0 | +0.04% | 0.72% | 0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 15.3 | +1.45% | 1.99% | 0.7 |
| UPLOAD Stage 0 | 15.2 | 15.2 | +0.09% | 0.31% | 0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.6 | +0.02% | 0.55% | 0.0 |
| UPLOAD Stage 0 :: Parse Frames | 4.5 | 4.4 | +0.24% | 1.47% | 0.2 |
| UPLOAD Stage 1 :: Parse Frames | 3.9 | 3.9 | -0.90% | 3.68% | -0.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.13% | 0.27% | 0.5 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | +0.47% | 0.60% | 0.8 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.38% | 0.71% | -0.5 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.33% | 0.66% | 0.5 |
| VRAM Session | 767.7 | 758.7 | +1.14% | 2.13% | 0.5 |

**Evaluator note (exp-1-seqwarm64-v1):** even though every 64 B line of each sequence segment was touched
in parallel before the serial walk, UPLOAD Decompress Sequences did not move (345.3 → 345.5 ms). The
cleanest reading is that **L2/MALL does not retain GPU reads of UPLOAD-heap (host, write-combined)
memory on RDNA4**: each read goes back over PCIe, so cache warming cannot help. Bytes must be held where
the consumer reads them: in **registers** (a deep-prefetch ring or wide loads, i.e. many bytes per round
trip) or **LDS** (cooperative staging). Do not re-propose L2 warming in any form (other strides, other
passes).

## exp-2-seq-chunkpf64-v1 — SingleStream FSE bitbuffer: 64B chunk-ahead VMEM prefetch window  [REJECT]

- time 2026-12-09T18:29:21, explorer `exp-2`, class `deep-prefetch`, stage `sequences`, on best `6c1e454`
- hypothesis: Lane 0 of DecompressSequences_SingleStream refills the backward bitbuffer with a demand (uniform, likely scalar s_buffer_load) dword load consumed immediately, so every new cache line of the source (and every refill if UPLOAD memory is not cached) is a fully exposed PCIe round trip on the serial FSE critical path. SMEM returns out of order so any prefetch via SMEM would be waited by the next kmcnt(0) (FSE element loads). Keeping the next 64-byte chunk in flight as VECTOR loads (loadcnt, separate from the scalar FSE/ICB loads) one chunk ahead gives ~16 refills (~16 sequences) of lead, enough to hide the DRAM/PCIe latency.
- verdict: **REJECT** — UPLOAD +0.73% Z 1.5 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 815.8 | 809.8 | +0.73% | 0.48% | 1.5 |
| UPLOAD Stage 2 | 773.9 | 768.0 | +0.74% | 0.49% | 1.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 346.4 | 343.2 | +0.94% | 0.47% | 2.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 323.0 | 320.9 | +0.63% | 0.60% | 1.0 |
| UPLOAD Stage 2 :: Decompress Literals | 70.5 | 69.9 | +0.76% | 0.62% | 1.2 |
| UPLOAD Stage 1 | 22.1 | 22.0 | +0.38% | 0.92% | 0.4 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.3 | +1.02% | 0.62% | 1.6 |
| UPLOAD Stage 0 | 15.2 | 15.2 | +0.12% | 0.26% | 0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.6 | +0.28% | 0.40% | 0.7 |
| UPLOAD Stage 0 :: Parse Frames | 4.4 | 4.5 | -1.27% | 1.83% | -0.7 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 4.0 | -0.39% | 4.45% | -0.1 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.33% | 0.57% | 0.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | +0.19% | 0.45% | 0.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.1 | 1.0 | +0.21% | 0.28% | 0.8 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +1.03% | 0.64% | 1.6 |
| VRAM Session | 723.3 | 724.1 | -0.11% | 0.19% | -0.6 |
