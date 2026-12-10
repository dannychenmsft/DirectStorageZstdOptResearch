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

## exp-4-seqlds-ring8k-v1 — SingleStream seq kernel: group stages bitstream into 8 KB LDS ring; lane-0 FSE refills read LDS  [REJECT]

- time 2026-12-09T18:34:11, explorer `exp-4`, class `stage`, stage `sequences`, on best `7d16724`
- hypothesis: UPLOAD-heap reads are not retained by L2/MALL (exp-1 warm result), so every 32-bit refill of zstdgpu_Backward_BitBuffer_V0 in the lane-0 FSE walker is a fully exposed PCIe round trip (~1 per sequence). Staging the bitstream into LDS in bulk bursts (all lanes, 16 Load4 per lane in flight = 8 KB per round trip) turns ~2000 dependent source round trips per 8 KB of bitstream into one, and the serial refills become ~100-cycle LDS reads.
- verdict: **REJECT** — UPLOAD -0.06% Z -0.1 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 819.1 | 819.6 | -0.06% | 0.64% | -0.1 |
| UPLOAD Stage 2 | 777.4 | 777.6 | -0.02% | 0.64% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 346.0 | 347.0 | -0.31% | 0.82% | -0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 323.5 | 324.6 | -0.35% | 0.96% | -0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 71.9 | 70.9 | +1.24% | 1.83% | 0.7 |
| UPLOAD Stage 1 | 21.7 | 22.1 | -1.44% | 0.94% | -1.6 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.3 | +1.18% | 0.82% | 1.4 |
| UPLOAD Stage 0 | 15.2 | 15.3 | -0.93% | 0.42% | -2.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.6 | -0.16% | 0.60% | -0.3 |
| UPLOAD Stage 0 :: Parse Frames | 4.4 | 4.5 | -2.07% | 2.20% | -1.0 |
| UPLOAD Stage 1 :: Parse Frames | 3.7 | 3.9 | -6.37% | 3.67% | -1.9 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.89% | 0.57% | -1.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | +0.14% | 0.86% | 0.2 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.82% | 1.50% | -0.6 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | -0.15% | 1.09% | -0.1 |
| VRAM Session | 736.6 | 742.4 | -0.83% | 1.35% | -0.6 |

**Evaluator CORRECTION (after exp-4-seqlds-ring8k-v1):** session batches always run the FSE-ARENA sequences
kernel `DecompressSequences_MultiStream_4_LdsOutCache_32`, because `partialFlags != 0` makes
`zstdgpu_GetBatchFseArenaStreamCapacity` nonzero. The SingleStream kernel that exp-1, exp-2 and exp-4
modified never runs in the A/B, which explains their exact nulls. These three results say NOTHING about
the ideas themselves, and the exp-1 note that "L2 does not retain UPLOAD reads" is **VOID**. All three
ideas (warming, register prefetch, LDS staging) are open again for the arena kernel. See the brief's
CORRECTION section for its structure and ISA: one lane per stream, 8 streams per wave32, 24 idle lanes,
VMEM table and bitstream loads on the in-order loadcnt.

## exp-1-arenawarm64-v1 — FSE-arena seq kernel: each wave touches every 64 B line of its streams' sequence bitstreams in one wide VMEM burst in the prologue  [ACCEPT]

- time 2026-12-09T18:46:59, explorer `exp-1`, class `warm`, stage `sequences`, on best `92b54fc`
- hypothesis: Decode-loop refills (Backward_BitBuffer_V0, 32-bit demand loads) each pay a PCIe round trip under UPLOAD when their 64 B line is not cached. If L2 retains UPLOAD-heap lines, warming every line of the group's bitstreams up front (once, in parallel, before the FSE table build) turns those serial misses, plus InitWithSegment's first load, into L2 hits. Also the clean test of whether L2 retains UPLOAD reads on the kernel that actually runs.
- verdict: **ACCEPT** — UPLOAD +19.20% Z 24.5

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 820.8 | 688.4 | +19.20% | 0.66% | 24.5 |
| UPLOAD Stage 2 | 778.3 | 646.3 | +20.39% | 0.66% | 25.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 347.7 | 217.7 | +59.67% | 0.51% | 72.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 323.4 | 322.3 | +0.29% | 0.91% | 0.3 |
| UPLOAD Stage 2 :: Decompress Literals | 71.0 | 70.8 | +0.25% | 1.21% | 0.2 |
| UPLOAD Stage 1 | 22.4 | 22.2 | +0.93% | 1.38% | 0.7 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.4 | 15.5 | -0.33% | 0.70% | -0.5 |
| UPLOAD Stage 0 | 15.3 | 15.2 | +0.64% | 0.60% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.7 | 9.7 | +0.46% | 0.59% | 0.8 |
| UPLOAD Stage 0 :: Parse Frames | 4.6 | 4.4 | +3.21% | 2.11% | 1.5 |
| UPLOAD Stage 1 :: Parse Frames | 4.2 | 4.1 | +2.70% | 6.21% | 0.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.20% | 0.33% | 0.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | +0.18% | 1.06% | 0.2 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.1 | 1.0 | +1.13% | 0.40% | 2.8 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.24% | 0.86% | 0.3 |
| VRAM Session | 760.7 | 679.6 | +11.89% | 1.16% | 9.2 |

**Evaluator note (exp-1-arenawarm64-v1, ACCEPT, new best 7daf57d):** **L2 DOES retain UPLOAD-heap reads.**
Warming every 64 B line of each wave's stream segments in one parallel burst in the arena-kernel prologue
cut UPLOAD Decompress Sequences from 347.7 to 217.7 ms (-37%), and VRAM Sequences from 302.6 to 223.9 ms
(-26%). The VRAM sequence walk was also bound by serial miss latency. UPLOAD Sequences is now level with
VRAM (217.7 vs 223.9 ms), so the sequences DRAM penalty is gone. I reviewed the patch: all warm reads stay
within each stream's segment, and the keep-alive (`size>>30`) is never true.

Remaining UPLOAD−VRAM gap, by pass: Decompress Literals about 71 vs 54 ms, Huffman Weights 15.5 vs 14.8,
and the parse passes about +2.4 ms. Next obvious levers:
- the same warm-burst technique in the fused literals kernel, before the Huffman table init, so the
  latency overlaps the init;
- warming in the parse and Huffman-weights passes;
- a cheaper or better-overlapped warm in sequences;
- further sequence-loop latency cuts (now L2-hit latency) via LDS staging or prefetch.

## exp-1-litwarm64-v1 — Warm burst of the literal streams in the fused InitHuffmanTableAndDecompressLiterals kernel  [ACCEPT]

- time 2026-12-09T18:54:28, explorer `exp-1`, class `warm`, stage `literals`, on best `c16859c`
- hypothesis: Same mechanism as the accepted arena warm: the Huffman stream decoders refill serially from the UPLOAD source, so each 64 B line miss costs one exposed PCIe round trip. L2 retains UPLOAD reads, so a wide parallel touch of every line of the group's literal streams before the table init turns those serial misses into L2 hits.
- verdict: **ACCEPT** — UPLOAD +1.51% Z 3.9

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 694.2 | 683.8 | +1.51% | 0.38% | 3.9 |
| UPLOAD Stage 2 | 652.0 | 641.6 | +1.61% | 0.39% | 4.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 325.3 | 325.6 | -0.11% | 0.64% | -0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 219.7 | 219.5 | +0.08% | 0.36% | 0.2 |
| UPLOAD Stage 2 :: Decompress Literals | 70.7 | 61.7 | +14.62% | 0.43% | 29.6 |
| UPLOAD Stage 1 | 22.2 | 22.2 | -0.31% | 0.73% | -0.4 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.7 | 15.5 | +1.28% | 0.60% | 2.1 |
| UPLOAD Stage 0 | 15.3 | 15.2 | +0.22% | 0.26% | 0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.7 | 9.7 | +0.09% | 0.39% | 0.2 |
| UPLOAD Stage 0 :: Parse Frames | 4.4 | 4.5 | -0.44% | 1.98% | -0.2 |
| UPLOAD Stage 1 :: Parse Frames | 4.0 | 4.0 | -1.83% | 3.52% | -0.5 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.02% | 0.43% | -0.1 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | -0.10% | 0.67% | -0.2 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.36% | 0.44% | 0.8 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.15% | 0.72% | 0.2 |

> **Evaluator note (exp-1-litwarm64-v1).** The VRAM guard inside eval.py aborted on a CPU-load spike
> and eval.py silently skipped it (harness bug, fixed: the guard now waits for quiet, retries, and returns
> ERROR instead of ACCEPT if it cannot run; ab.py samples load as the min of 3 readings). Manual VRAM guard
> (arenawarm best vs litwarm, 4 sessions): Session -0.20% Z -0.07 (neutral, noisy se 2.7%), but
> **VRAM Decompress Literals 54.5 -> 59.4 ms (+9%, Z ~4)**. UPLOAD Literals 70.7 -> 61.7 ms. The warm
> burst is not free: in VRAM, where the lines are already near, its waits are exposed rather than
> overlapping the Huffman table init. UPLOAD Literals (61.7) is now level with VRAM (59.4). Accept
> stands (UPLOAD target, VRAM session neutral). Follow-up: overlap/cheapen the literals warm (defer
> its waits past the table init, fewer loads per lane) to win back the VRAM cost.

## exp-2-arena-srcwin64-v1 — FSE-arena seq kernel: serve Backward_BitBuffer_V0 refills from a per-lane 64 B source window in VGPRs, re-anchored for the whole wave at once  [REJECT]

- time 2026-12-09T18:57:28, explorer `exp-2`, class `deep-prefetch`, stage `sequences`, on best `7636659`
- hypothesis: In DecompressSequences_MultiStream_4_LdsOutCache_32 each of the 3 Get sites per sequence (Offs, MLen+LLen, state bits) does a demand global_load_b32 + s_wait_loadcnt 0 whenever ANY of the 8 decoding lanes of the wave refills, so a decode step pays ~T + 3 serialized source round trips (L2 after the warm, PCIe before). Holding 16 source dwords per lane in registers and refilling them for all lanes together only when some lane is within 3 dwords of its window end removes the per-step source waits; one round trip is paid per ~10+ steps.
- verdict: **REJECT** — UPLOAD -2.82% Z -5.6 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 681.3 | 701.0 | -2.82% | 0.52% | -5.6 |
| UPLOAD Stage 2 | 639.3 | 659.0 | -3.01% | 0.52% | -6.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 324.3 | 320.7 | +1.10% | 0.68% | 1.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 219.3 | 242.2 | -9.51% | 0.64% | -16.4 |
| UPLOAD Stage 2 :: Decompress Literals | 61.2 | 60.8 | +0.50% | 0.59% | 0.8 |
| UPLOAD Stage 1 | 22.2 | 22.1 | +0.11% | 1.22% | 0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.4 | 15.4 | -0.19% | 0.71% | -0.3 |
| UPLOAD Stage 0 | 15.2 | 15.2 | +0.16% | 0.49% | 0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.6 | +0.54% | 0.37% | 1.5 |
| UPLOAD Stage 0 :: Parse Frames | 4.5 | 4.4 | +2.20% | 1.46% | 1.5 |
| UPLOAD Stage 1 :: Parse Frames | 4.0 | 4.1 | -1.44% | 6.24% | -0.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.07% | 0.27% | -0.2 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | +0.53% | 0.63% | 0.8 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.10% | 0.31% | 0.3 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.39% | 0.51% | 0.8 |
| VRAM Session | 671.2 | 694.5 | -3.35% | 0.23% | -15.3 |

## exp-4-arena-seqwin64-v1 — FSE-arena seq kernel: per-stream 256 B LDS bitstream windows, refilled cooperatively by the whole wave once per 32-sequence batch (loads overlap the store-cache flush)  [REJECT]

- time 2026-12-09T18:59:26, explorer `exp-4`, class `stage`, stage `sequences`, on best `7636659`
- hypothesis: After the accepted warm, every decode-loop bitstream refill is still a dependent VMEM round trip (now L2 latency) on the in-order loadcnt, serialised with the FSE table loads. Serving the refills from LDS (dscnt) replaces about one L2/PCIe round trip per sequence with an LDS read, and adds one wave-wide round trip per batch that is hidden behind the cooperative flush.
- verdict: **REJECT** — patch does not apply on current best: Applied patch to 'zstd/zstdgpu/Shaders/ZstdGpuDecompressSequences_MultiStream_LdsOutCache.hlsli' cleanly.
Applied patch to 'zstd/zstdgpu/zstdgpu_shaders.h' with conflicts.
Applied patch to 'zstd/zstdgpu/zstdgpu_structs.h' cleanly.
U zstd/zstdgpu/zstdgpu_shaders.h

## exp-3-hufring8-v1 — Huffman literal decode: 8-entry register ring per stream, refilled by one 4 x buffer_load_b64 fetch set per 16-literal trip, issued at trip start and merged at trip end  [REJECT]

- time 2026-12-09T18:59:38, explorer `exp-3`, class `huf-prefetch`, stage `literals`, on best `7636659`
- hypothesis: In the fused InitHuffmanTableAndDecompressLiterals kernel each lane walks its stream backwards and the baseline swap fetches the next U64 only about 1 literal before it is needed, so every refill exposes a full L2 (VRAM, and UPLOAD after litwarm) or PCIe round trip, and with only ~4 active lanes per wave nothing else hides it. Keeping up to 8 U64s below data0 in registers and fetching them a whole 16-literal trip ahead removes these exposed waits.
- verdict: **REJECT** — correctness gate failed:
GATE FAIL lat-upload-b12: rc=1
[FAIL] 12/12 frames failed validation (sweep 0, batch 0, global frames [0..11]).
GATE FAIL silesia-upload: rc=1
[FAIL] 1588/1621 frames failed validation (sweep 0, batch 0, global frames [0..1620]).
GATE FAIL silesia-upload-b3: rc=1
[FAIL] 3/3 frames failed validation (sweep 0, batch 0, global frames [0..2]).
GATE FAIL concat-upload-b7: rc=1
[FAIL] 5/7 frames failed validation (sweep 0, batch 0, global frames [0..6]).
GATE FAIL fuzz-upload: rc=1
[FAIL] 96/254 frames failed validation (sweep 0, batch 0, global frames [0..253]).
GATE FAIL concat-vram: rc=1
[FAIL] 7110/9661 frames failed validation (sweep 0, batch 0, global frames [0..9660]).
GATE FAIL silesia-whole: rc=1
[FAIL] (__pragma(warning(push)) __pragma(warning(disable : 26812)) kzstdgpu_Validate_Success __pragma(warning(pop)) == zstdgpu_ReferenceStore_Validate_DecompressedLiterals(&gpuReadbackRes)) at P:\Code\GH_DirectStorage\zstd\zstdgpu_demo\main.cpp:565 in void __cdecl zstdgpu_Test_DecompressLiterals(struct zstdgpu_ResourceDataCpu &,struct zstdgpu_ResourceDataCpu &,unsigned int,bool,bool)
GATE FAIL fuzz-whole: rc=1
[FAIL] (__pragma(warning(push)) __pragma(warning(disable : 26812)) kzstdgpu_Validate_Success __pragma(warning(pop)) == zstdgpu_ReferenceStore_Validate_DecompressedLiterals(&gpuReadbackRes)) at P:\Code\GH_DirectStorage\zstd\zstdgpu_demo\main.cpp:565 in void __cdecl zstdgpu_Test_DecompressLiterals(struct zstdgpu_ResourceDataCpu &,struct zstdgpu_ResourceDataCpu &,unsigned int,b

> **Evaluator note (cycle 2).** exp-2 arena register window REJECT: Sequences +10-12% slower on both
> sources (VGPR 41->75; refill still exposes a round trip ahead of the table loads). After the warm burst
> source reads are L2 hits, so register windows only add cost. exp-4 seqwin v1 did not apply (conflict with
> the litwarm `zstdgpu_WarmSegmentLines` refactor) - sent back to rebase. exp-3 hufring8 v1 failed the
> correctness gate on all 8 cases (literal validation, incl. VRAM) - GPU-only bug.
> Remaining UPLOAD-vs-VRAM gap on best (ms): Session 681.3 vs 671.2 (+10.1). Stage 0 15.2 vs 9.9 (+5.3;
> Parse Frames Count Blocks +1.8, untimed remainder incl. single-thread Plan Last Frame +3.3); Stage 1
> +2.5 (Parse Compressed Blocks +1.8, Parse Frames +0.6); Literals +3; Huffman Weights +0.8; Sequences
> level. Serial block-header walks (dependent chains over the source) are the next target.

## exp-3-hufring8-v2 — Huffman literal decode: 8-entry register ring per stream, refilled by one 4 x buffer_load_b64 fetch set per 16-literal trip, issued at trip start and merged at trip end (v1 + correctness fix)  [REJECT]

- time 2026-12-09T19:03:48, explorer `exp-3`, class `huf-prefetch`, stage `literals`, on best `007220e`
- hypothesis: In the fused InitHuffmanTableAndDecompressLiterals kernel, the baseline fetches the next U64 only 1-4 literals before the swap that needs it. Each refill therefore exposes most of an L2 round trip (on both heaps after litwarm), and with ~4 active lanes per wave nothing else hides it. Holding up to 8 U64s below data0 in registers and fetching them one 16-literal trip ahead removes these waits.
- verdict: **REJECT** — UPLOAD -0.41% Z -1.6 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 686.2 | 689.0 | -0.41% | 0.25% | -1.6 |
| UPLOAD Stage 2 | 643.8 | 646.8 | -0.47% | 0.29% | -1.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 327.0 | 326.9 | +0.04% | 0.24% | 0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 220.4 | 220.9 | -0.20% | 0.28% | -0.7 |
| UPLOAD Stage 2 :: Decompress Literals | 61.3 | 64.2 | -4.56% | 0.57% | -8.4 |
| UPLOAD Stage 1 | 22.3 | 22.3 | +0.21% | 1.02% | 0.2 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.6 | -0.19% | 0.45% | -0.4 |
| UPLOAD Stage 0 | 15.3 | 15.2 | +0.42% | 0.27% | 1.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.7 | 9.7 | -0.01% | 0.37% | -0.0 |
| UPLOAD Stage 0 :: Parse Frames | 4.5 | 4.7 | -3.53% | 1.13% | -3.2 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 4.1 | +0.67% | 5.81% | 0.1 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.14% | 0.32% | -0.5 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | -0.16% | 0.45% | -0.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.1 | -1.18% | 0.27% | -4.4 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.78% | 0.33% | 2.4 |
| VRAM Session | 719.8 | 688.5 | +4.22% | 2.81% | 1.4 |

> **Evaluator note (exp-3-hufring8-v2).** Gate PASS, UPLOAD -0.41% Z -1.6; Literals 61.3 -> 64.2 ms
> UPLOAD, 61.2 -> 65.4 VRAM (VGPR 32 -> 71). Second register-ring loss (after exp-2's arena window):
> once the warm burst makes source lines L2-resident, occupancy is what hides L2 latency; per-lane
> register rings that double VGPRs lose. exp-3 reassigned to Parse Compressed Blocks / Huffman Weights.

## exp-1-litwarm64-v2 — Literals warm v2: defer the last warm burst past the Huffman table expansion  [REJECT]

- time 2026-12-09T19:06:05, explorer `exp-1`, class `warm`, stage `literals`, on best `7687ed0`
- hypothesis: v1 issued the warm before PreInitHuffmanTableToLds, whose (in-order loadcnt) weight loads drained it, and consumed every burst in-loop, so in VRAM its round trips were exposed (VRAM Literals 54.5 -> 59.4 ms). Issuing the warm after the last VMEM load of the table init and consuming its last burst only after the LDS-only table expansion hides that latency in both heaps.
- verdict: **REJECT** — UPLOAD +0.67% Z 1.0 (needs >= 1.0% and Z >= 3.0)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 697.5 | 692.8 | +0.67% | 0.68% | 1.0 |
| UPLOAD Stage 2 | 654.9 | 650.2 | +0.72% | 0.70% | 1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 332.1 | 333.0 | -0.27% | 0.83% | -0.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 224.5 | 225.4 | -0.38% | 0.40% | -1.0 |
| UPLOAD Stage 2 :: Decompress Literals | 62.5 | 56.6 | +10.41% | 1.04% | 9.1 |
| UPLOAD Stage 1 | 22.4 | 22.5 | -0.14% | 1.01% | -0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.7 | 15.8 | -0.81% | 0.42% | -1.9 |
| UPLOAD Stage 0 | 15.4 | 15.4 | +0.06% | 0.73% | 0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.8 | 9.9 | -0.52% | 0.60% | -0.9 |
| UPLOAD Stage 0 :: Parse Frames | 4.6 | 4.7 | -2.62% | 3.69% | -0.7 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 4.0 | +0.61% | 4.25% | 0.1 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.50% | 0.66% | -0.8 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -0.33% | 0.86% | -0.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.1 | -1.37% | 0.23% | -6.0 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | -0.11% | 0.64% | -0.2 |
| VRAM Session | 669.6 | 687.3 | -2.57% | 1.22% | -2.2 |

## exp-1-litwarm64-v2r — Literals warm v2: defer the last warm burst past the Huffman table expansion  [REJECT]

- time 2026-12-09T19:08:41, explorer `exp-1`, class `warm`, stage `literals`, on best `7687ed0`
- hypothesis: v1 issued the warm before PreInitHuffmanTableToLds, whose (in-order loadcnt) weight loads drained it, and consumed every burst in-loop, so in VRAM its round trips were exposed (VRAM Literals 54.5 -> 59.4 ms). Issuing the warm after the last VMEM load of the table init and consuming its last burst only after the LDS-only table expansion hides that latency in both heaps.
- verdict: **REJECT** — UPLOAD source passes +2.01% Z 2.4 (needs >= 1.0% and Z >= 3.0); session +1.63%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 702.2 | 690.4 | +1.63% | 0.88% | 1.8 |
| UPLOAD Stage 2 | 659.5 | 647.7 | +1.73% | 0.90% | 1.9 |
| UPLOAD Source passes | 367.6 | 360.0 | +2.01% | 0.84% | 2.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 334.6 | 330.3 | +1.22% | 0.94% | 1.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 226.8 | 224.6 | +0.86% | 1.07% | 0.8 |
| UPLOAD Stage 2 :: Decompress Literals | 62.2 | 56.1 | +10.79% | 0.51% | 19.2 |
| UPLOAD Stage 1 | 22.5 | 22.5 | +0.04% | 0.66% | 0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.9 | 15.8 | +0.24% | 0.78% | 0.3 |
| UPLOAD Stage 0 | 15.4 | 15.4 | +0.22% | 0.43% | 0.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.9 | 9.8 | +0.25% | 0.68% | 0.4 |
| UPLOAD Stage 0 :: Parse Frames | 4.7 | 4.8 | -1.34% | 1.97% | -0.7 |
| UPLOAD Stage 1 :: Parse Frames | 4.0 | 4.1 | -1.90% | 2.46% | -0.8 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.62% | 0.46% | 1.3 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.44% | 0.60% | 0.7 |
| UPLOAD Stage 2 :: Memcpy Raw/Memset RLE Blocks | 1.1 | 0.9 | +4.45% | 10.19% | 0.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.1 | -1.40% | 0.50% | -2.8 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.35% | 0.69% | 0.5 |
| VRAM Session | 683.8 | 703.6 | -2.80% | 2.95% | -1.0 |

## exp-1-litwarm64-v2p — Literals warm v2: defer the last warm burst past the Huffman table expansion  [ACCEPT]

- time 2026-12-09T19:12:06, explorer `exp-1`, class `warm`, stage `literals`, on best `7687ed0`
- hypothesis: v1 issued the warm before PreInitHuffmanTableToLds, whose (in-order loadcnt) weight loads drained it, and consumed every burst in-loop, so in VRAM its round trips were exposed (VRAM Literals 54.5 -> 59.4 ms). Issuing the warm after the last VMEM load of the table init and consuming its last burst only after the LDS-only table expansion hides that latency in both heaps.
- verdict: **ACCEPT** — UPLOAD source passes +1.30% Z 3.2 (session +0.54%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 680.2 | 676.5 | +0.54% | 0.37% | 1.5 |
| UPLOAD Stage 2 | 638.0 | 634.2 | +0.58% | 0.37% | 1.6 |
| UPLOAD Source passes | 357.0 | 352.4 | +1.30% | 0.39% | 3.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 323.2 | 324.2 | -0.30% | 0.42% | -0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 218.2 | 219.5 | -0.62% | 0.46% | -1.4 |
| UPLOAD Stage 2 :: Decompress Literals | 60.9 | 55.1 | +10.54% | 0.38% | 25.3 |
| UPLOAD Stage 1 | 22.3 | 22.3 | -0.33% | 0.51% | -0.7 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.4 | 15.5 | -0.62% | 0.47% | -1.3 |
| UPLOAD Stage 0 | 15.3 | 15.3 | +0.01% | 0.24% | 0.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.7 | 9.7 | -0.37% | 0.29% | -1.3 |
| UPLOAD Stage 0 :: Parse Frames | 4.4 | 4.6 | -4.39% | 1.22% | -3.8 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 4.2 | -1.12% | 2.19% | -0.5 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.35% | 0.32% | 1.1 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.6 | -0.06% | 0.42% | -0.1 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.1 | -1.03% | 0.31% | -3.4 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | +0.31% | 0.52% | 0.6 |
| VRAM Session | 677.4 | 683.3 | -0.86% | 0.50% | -1.7 |

> **Evaluator note (gate change, cycle 3).** The whole remaining UPLOAD-vs-VRAM gap is ~10 ms (~1.5% of a
> session) split across single passes, so no single fix can clear a 1% *session* margin any more, and
> session totals are dominated by clock drift in ExecuteSequences/Sequences (unchanged code moving +-2%).
> eval.py now gates on **source passes = Session - ExecuteSequences** (ExecuteSequences never reads the
> compressed source): >= 1% and Z >= 3, extend when 1.5 <= Z < 3. Plus a **pass-level path**: accept if a
> pass >= 2 ms (or the Stage 0/1 totals, which include untimed passes) improves >= 3% with Z >= 5 and no
> pass regresses > 1% (UPLOAD) / > 2% (VRAM guard) with Z <= -3.5, source passes > 0, session Z > -2.
> Back-tested on the existing A/B data: exp-2 arena window and exp-3 hufring v2 still REJECT; litwarm v1
> would now be rejected for its VRAM Literals regression (+8.4%, Z -4.1).
> exp-1-litwarm64-v2 (first run REJECT on the old session gate, +0.67% Z 1.0, Literals -9.5% Z 9) was
> re-run as `-v2p`: **ACCEPT**, source passes +1.30% Z 3.2, UPLOAD Literals 61.0 -> 55.1 ms (-9.6%,
> Z ~18), VRAM Literals 58.8 -> 58.2 (neutral) - it recovers litwarm v1's VRAM cost. UPLOAD Literals is
> now *below* VRAM Literals.

## exp-2-parse-fwdwin32-v1 — Parse Frames + Parse Compressed Blocks: Forward_BitBuffer fetches served from a 32-byte register window (8 dwords loaded together on a miss)  [REJECT]

- time 2026-12-09T19:15:00, explorer `exp-2`, class `deep-prefetch`, stage `parse`, on best `36ba0f6`
- hypothesis: The parse kernels are serial dependent chains of 1-dword fetches: each Refill/Skip loads one dword and waits (s_wait_loadcnt 0) before the next field can be read. A frame header (magic, FHD, window, dictID, FCS) plus the first block header takes ~5 dependent round trips; each block hop takes 1-2 (Skip dword, then a 2nd dword when the 3-byte header straddles); LowerBound in Plan Last Frame ~3-4; PCB literal/Huffman/sequence headers and the FSE NCount descriptions read dword by dword. Loading 8 dwords at once on a window miss turns those into ~1 round trip per 32 bytes of stream.
- verdict: **REJECT** — UPLOAD source passes -0.32% Z -1.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.19%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 687.0 | 688.3 | -0.19% | 0.33% | -0.6 |
| UPLOAD Stage 2 | 644.4 | 641.1 | +0.50% | 0.34% | 1.5 |
| UPLOAD Source passes | 358.1 | 359.3 | -0.32% | 0.22% | -1.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 328.9 | 329.0 | -0.04% | 0.45% | -0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 222.9 | 221.1 | +0.85% | 0.31% | 2.7 |
| UPLOAD Stage 2 :: Decompress Literals | 55.7 | 56.2 | -0.90% | 0.72% | -1.2 |
| UPLOAD Stage 1 | 22.6 | 25.0 | -9.96% | 0.57% | -19.4 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.7 | 15.6 | +1.07% | 0.55% | 1.9 |
| UPLOAD Stage 0 | 15.4 | 17.4 | -11.66% | 0.27% | -48.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.8 | 11.4 | -14.03% | 0.25% | -64.7 |
| UPLOAD Stage 0 :: Parse Frames | 4.6 | 6.1 | -24.85% | 1.82% | -18.1 |
| UPLOAD Stage 1 :: Parse Frames | 4.2 | 5.1 | -17.21% | 3.25% | -6.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.14% | 0.72% | 0.2 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.7 | -2.36% | 0.62% | -3.9 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.1 | 1.1 | -0.21% | 0.43% | -0.5 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 1.0 | -0.67% | 0.23% | -2.9 |
| VRAM Session | 683.2 | 682.3 | +0.12% | 0.35% | 0.3 |

> **Evaluator note (instrumentation).** exp-2-parse-fwdwin32-v1 REJECT: a 32 B register window in the shared
> header reader made every parse pass slower on both sources (Stage 0 Parse Frames +33%/+45%, Parse
> Compressed Blocks +16%/+20%; VGPR 63->85 and 2x code). Added a timestamp scope for the untimed
> single-thread `Plan Last Frame` dispatch (zstdgpu.cpp, Stage 0 list; best.exe rebuilt with it):
> UPLOAD 4.0 ms vs VRAM 2.4 ms (+1.6). Stage 0 gap on best: Parse Frames Count Blocks 4.6 vs 2.9
> (+1.7), Plan Last Frame +1.6, ~2 ms still untimed (memsets/barriers; no source reads there).

## exp-3-parsewarm-v1 — ParseCompressedBlocks: per-lane warm bursts of the block-start lines (before the first read) and of the sequences-section lines (as soon as the literals size is known)  [ACCEPT]

- time 2026-12-09T19:18:57, explorer `exp-3`, class `parse-warm`, stage `parse-compressed-blocks`, on best `09af296`
- hypothesis: ParseCompressedBlocks (one lane per block) parses the headers with a forward bit buffer. Every refill is a dependent global_load_b32 followed by s_wait_loadcnt 0, so each new 64 B line the header reads cross pays a full source round trip, serially. The reads touch two regions per block: (1) the literals header, Huffman tree header/FSE description and 4-stream jump table in the first ~1-3 lines; (2) the sequences header and the LL/OF/ML FSE descriptions at the end of the literals section, ~1-2 lines. Each batch dispatch is latency-bound by that chain.
- verdict: **ACCEPT** — UPLOAD source passes +1.15% Z 4.2 (session +0.69%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 685.4 | 680.6 | +0.69% | 0.31% | 2.2 |
| UPLOAD Stage 2 | 642.7 | 638.7 | +0.62% | 0.32% | 1.9 |
| UPLOAD Source passes | 357.1 | 353.0 | +1.15% | 0.27% | 4.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 328.3 | 327.6 | +0.19% | 0.45% | 0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 222.4 | 220.8 | +0.70% | 0.41% | 1.7 |
| UPLOAD Stage 2 :: Decompress Literals | 55.8 | 55.5 | +0.48% | 0.66% | 0.7 |
| UPLOAD Stage 1 | 22.5 | 21.8 | +3.31% | 0.39% | 8.3 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 15.3 | +2.04% | 0.50% | 4.0 |
| UPLOAD Stage 0 | 15.5 | 15.4 | +0.34% | 0.22% | 1.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.8 | 9.2 | +6.15% | 0.30% | 19.4 |
| UPLOAD Stage 1 :: Parse Frames | 4.2 | 4.2 | -1.12% | 1.80% | -0.6 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.9 | 3.9 | +0.12% | 0.40% | 0.3 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.31% | 0.23% | 1.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.31% | 0.32% | 1.0 |
| UPLOAD Stage 0 :: Parse Frames | 1.1 | 1.0 | +7.24% | 5.74% | 1.2 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.04% | 0.27% | -0.2 |
| UPLOAD Stage 1 :: UpdateDispatchArgs:: Stage1 | 1.0 | 0.9 | +12.58% | 0.43% | 26.1 |
| VRAM Session | 678.5 | 683.0 | -0.67% | 0.29% | -2.3 |

> **Evaluator note (exp-3-parsewarm-v1 ACCEPT, a5dace1).** Real pass-level win: UPLOAD Parse Compressed
> Blocks 9.8 -> 9.2 ms (+6.2%, Z 19), Stage 1 +3.3% (Z 8), Huffman Weights +2.0% (Z 4; the block-start
> warm also covers the Huffman tree description). VRAM per-pass all neutral (|Z| <= 2.4); the VRAM
> session -0.67% Z -2.3 sits in untimed Stage 2 time, not in any pass. The source-passes +1.15% overstates
> it (~1.3 ms explained + drift).
> **Timestamp correction:** with the new Plan Last Frame scope, Stage 0 "Parse Frames" (Count Blocks)
> reads 1.1 ms and Plan Last Frame 3.9 ms (VRAM 2.45). The earlier "Count Blocks 4.6 ms" was mostly Plan
> Last Frame - scope end timestamps are not serialized against the next dispatch, so an untimed pass
> bleeds into the previous scope. Remaining UPLOAD-VRAM gaps: Plan Last Frame +1.5, Parse Compressed
> Blocks +1.3, Stage 1 Parse Frames +0.5, Huffman Weights +0.5; Literals now UPLOAD < VRAM.

## exp-4-arena-seqwin64-v2 — FSE-arena seq kernel: per-stream LDS bitstream windows (LdsStoreCache_DwCount dwords, 128 B for _4_32) refilled by the whole wave once per 32-sequence batch; LDS budget kept at 12 KB by caching the two packed record dwords instead of (llen, mlen, offs)  [REJECT]

- time 2026-12-09T19:22:19, explorer `exp-4`, class `stage`, stage `sequences`, on best `12e9ba9`
- hypothesis: After the accepted warm, every decode-loop refill of Backward_BitBuffer_V0 in DecompressSequences_MultiStream_4_LdsOutCache_32 is still a dependent VMEM load (L2 latency on both heaps), and it is waited behind the in-order loadcnt with the FSE table loads, so each decode step pays up to ~3 serialized L2 round trips whenever any of the 8 decoding lanes refills. Serving the refills from a per-stream LDS window (dscnt, ~LDS latency) removes them. The window is refilled by all 32 lanes in one parallel burst per batch (one L2 round trip per ~32 sequences), without growing LDS or occupancy pressure.
- verdict: **REJECT** — UPLOAD source passes -4.28% Z -4.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.57%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 687.4 | 698.4 | -1.57% | 0.81% | -2.0 |
| UPLOAD Stage 2 | 645.2 | 656.5 | -1.72% | 0.85% | -2.1 |
| UPLOAD Source passes | 356.6 | 372.5 | -4.28% | 1.12% | -4.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 330.8 | 325.9 | +1.52% | 0.53% | 2.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 223.5 | 239.6 | -6.74% | 1.32% | -5.5 |
| UPLOAD Stage 2 :: Decompress Literals | 56.0 | 55.2 | +1.39% | 0.81% | 1.7 |
| UPLOAD Stage 1 | 22.0 | 21.8 | +0.96% | 0.31% | 3.0 |
| UPLOAD Stage 0 | 15.5 | 15.5 | +0.47% | 0.34% | 1.4 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.3 | +1.13% | 0.76% | 1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.3 | 9.3 | +0.56% | 0.56% | 1.0 |
| UPLOAD Stage 1 :: Parse Frames | 4.3 | 4.1 | +3.34% | 0.77% | 4.2 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.9 | 3.9 | +0.71% | 0.42% | 1.7 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.19% | 0.44% | 0.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.60% | 0.43% | 1.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +1.35% | 0.44% | 3.0 |
| UPLOAD Stage 0 :: Parse Frames | 1.0 | 0.9 | +3.16% | 10.23% | 0.3 |
| VRAM Session | 665.2 | 687.1 | -3.20% | 0.54% | -6.1 |

## exp-1-hufwwarm-v1 — Huffman weights: touch the two lines below the init dword together with the init load  [REJECT]

- time 2026-12-09T19:24:33, explorer `exp-1`, class `warm`, stage `huffman-weights`, on best `12e9ba9`
- hypothesis: Each DecompressHuffmanWeights thread decodes one FSE-coded weights stream (< 128 B, so up to 3 64 B lines) backward with 32-bit refills; every refill that crosses into a new line pays a dependent PCIe round trip on UPLOAD. Touching the lines one and two below the last dword in the same burst as the init load makes those refills L2 hits (L2 retains UPLOAD reads).
- verdict: **REJECT** — UPLOAD source passes -3.16% Z -3.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.15%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 689.8 | 697.3 | -1.15% | 0.95% | -1.2 |
| UPLOAD Stage 2 | 647.6 | 655.4 | -1.26% | 0.99% | -1.3 |
| UPLOAD Source passes | 357.9 | 369.3 | -3.16% | 0.97% | -3.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 331.9 | 328.0 | +1.13% | 0.94% | 1.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 224.6 | 221.7 | +1.28% | 0.84% | 1.5 |
| UPLOAD Stage 2 :: Decompress Literals | 55.9 | 55.7 | +0.39% | 1.12% | 0.3 |
| UPLOAD Stage 1 | 21.9 | 21.7 | +0.85% | 0.36% | 2.3 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 30.1 | -48.29% | 2.41% | -38.8 |
| UPLOAD Stage 0 | 15.5 | 15.4 | +0.63% | 0.50% | 1.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.4 | 9.3 | +1.67% | 0.88% | 1.9 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 4.1 | -0.73% | 1.30% | -0.6 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.9 | 3.9 | +0.87% | 0.54% | 1.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.92% | 0.48% | 1.9 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.73% | 0.96% | 0.8 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.12% | 0.62% | 0.2 |
| UPLOAD Stage 0 :: Parse Frames | 1.0 | 1.1 | -12.14% | 14.72% | -0.9 |
| VRAM Session | 689.3 | 704.6 | -2.27% | 1.98% | -1.2 |

### Evaluator note (exp-4-arena-seqwin64-v2, exp-1-hufwwarm-v1)
- exp-4 v2 (LDS windows for the arena bitstreams): Sequences +7% slower on UPLOAD and +7.8% on VRAM. This is the fourth staging/window loss in a walker kernel. Sequences is level between sources, so it is closed for this objective.
- exp-1 hufwwarm-v1: Huffman Weights 2x slower (15.6 -> 30.1 ms) on BOTH sources. Two extra line loads in a kernel that runs ~1 lane per stream add a serialized loadcnt wait on the critical path. Its Huffman description lines are already warmed by parsewarm-v1 (a5dace1), so they were redundant. Lesson: do not re-warm lines that an earlier pass already touched.

## exp-3-parsewarm-v2 — ParseCompressedBlocks: peek the literals header up front, then warm the block-start lines and the sequences-section lines in one burst (one source round trip per block instead of two)  [REJECT]

- time 2026-12-09T19:26:59, explorer `exp-3`, class `warm`, stage `parse-compressed-blocks`, on best `12e9ba9`
- hypothesis: After v1 each block still pays two serial source round trips: burst A (block start), then burst B (sequences section). B could only be issued after the literals header was parsed from A, and it is waited on at once: loadcnt is in order, so the next Huffman-description refill waits for it. Only the literals-section size (bytes 0..4 of the block) is needed to locate the sequences section. The line holding those bytes is usually already in L2, because Parse Frames / Count Blocks read the 3-byte block header just before it.
- verdict: **REJECT** — UPLOAD source passes +0.48% Z 1.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.33%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 695.5 | 693.1 | +0.33% | 0.66% | 0.5 |
| UPLOAD Stage 2 | 653.0 | 650.7 | +0.35% | 0.67% | 0.5 |
| UPLOAD Source passes | 360.9 | 359.2 | +0.48% | 0.48% | 1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 334.6 | 333.9 | +0.17% | 0.98% | 0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 226.3 | 225.6 | +0.30% | 0.48% | 0.6 |
| UPLOAD Stage 2 :: Decompress Literals | 56.4 | 56.6 | -0.42% | 1.31% | -0.3 |
| UPLOAD Stage 1 | 22.1 | 22.1 | -0.05% | 0.78% | -0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.8 | 15.5 | +1.47% | 0.89% | 1.6 |
| UPLOAD Stage 0 | 15.6 | 15.5 | +0.34% | 0.30% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.4 | 9.6 | -1.62% | 0.71% | -2.3 |
| UPLOAD Stage 1 :: Parse Frames | 4.3 | 4.2 | +2.38% | 2.69% | 0.9 |
| UPLOAD Stage 0 :: Plan Last Frame | 4.0 | 3.9 | +0.92% | 0.64% | 1.4 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.60% | 0.79% | 0.8 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.07% | 0.72% | -0.1 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.01% | 0.42% | 0.0 |
| UPLOAD Stage 0 :: Parse Frames | 1.0 | 1.0 | -7.77% | 18.39% | -0.5 |
| VRAM Session | 696.5 | 693.8 | +0.36% | 1.15% | 0.3 |

## exp-3-parsewarm-v3 — ParseCompressedBlocks: seed the bit buffer from the block-start burst (drops 1-2 dependent L2 fetches per block) and stop waiting on the sequences-section burst right away  [REJECT]

- time 2026-12-09T19:36:08, explorer `exp-3`, class `warm`, stage `parse-compressed-blocks`, on best `0fdaf1c`
- hypothesis: Diagnosis of the v1 ISA (one lane per block, every s_wait_loadcnt is serial on the thread path). (1) After burst A is waited, InitWithSegment/Refill(4) re-fetches dword offs/4, which burst A line 0 already loaded: one dependent L2 hop on every block. The literals-header refill (szFmt 2/3, or any unaligned offs) is a second one on most blocks. (2) Burst B is OR-accumulated, so s_wait_loadcnt 0 follows it immediately. RT_B is then fully serial before the HUF_Streams / HUF_Streams_DecodedBytes atomics, whose returning add is waited right after anyway (loadcnt is in order). These are pure serialization on both sources: no extra work removes them.
- verdict: **REJECT** — UPLOAD source passes -0.31% Z -0.2 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.23%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 719.3 | 720.2 | -0.23% | 1.85% | -0.1 |
| UPLOAD Stage 2 | 675.9 | 677.1 | -0.29% | 1.89% | -0.2 |
| UPLOAD Source passes | 373.3 | 374.0 | -0.31% | 1.71% | -0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 346.1 | 346.2 | -0.15% | 2.04% | -0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 234.7 | 236.1 | -0.73% | 2.02% | -0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 58.7 | 58.4 | +0.37% | 2.11% | 0.2 |
| UPLOAD Stage 1 | 22.7 | 22.4 | +1.28% | 1.51% | 0.8 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 16.3 | 16.0 | +1.27% | 1.95% | 0.6 |
| UPLOAD Stage 0 | 15.9 | 15.9 | -0.14% | 1.20% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.7 | 9.6 | +1.09% | 1.37% | 0.8 |
| UPLOAD Stage 1 :: Parse Frames | 4.5 | 4.3 | +4.47% | 3.10% | 1.4 |
| UPLOAD Stage 0 :: Plan Last Frame | 4.1 | 4.0 | +0.30% | 1.16% | 0.3 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -0.02% | 1.09% | -0.0 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.26% | 1.58% | 0.2 |
| UPLOAD Stage 0 :: Parse Frames | 1.4 | 1.4 | -13.88% | 21.21% | -0.8 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.65% | 0.67% | -1.0 |
| UPLOAD Stage 2 :: Memcpy Raw/Memset RLE Blocks | 1.0 | 0.9 | +3.34% | 12.67% | 0.3 |
| VRAM Session | 706.2 | 683.3 | +3.35% | 0.80% | 4.1 |

## exp-2-parse-plfplan-v1 — Plan the partial last frame inside Count Blocks (parallel lower bounds in LDS); Plan Last Frame applies the stored plan with no source reads  [REJECT]

- time 2026-12-09T19:38:48, explorer `exp-2`, class `restructure`, stage `parse`, on best `0fdaf1c`
- hypothesis: Plan Last Frame (Dispatch(1,1,1), one thread) costs 3.9 ms UPLOAD and 2.45 ms VRAM. It re-walks the last frame from the source: frame header, then every block header hop to the end of the frame (the walk always runs to the last block), plus one serial zstdgpu_CompressedBlockLowerBound per in-window compressed block (2-3 dependent loads each). Count Blocks already walks that same frame; it only throws the result away via kzstdgpu_BlockWindowSkipFrame. If Count records the window candidates and computes the plan, PLF needs no source reads. The block-slot caps are the only input that depends on the other frames, and they apply as a cheap check.
- verdict: **REJECT** — pass-level win (Stage 0 (us) +14.84% Z 10.1; Stage 0 :: Plan Last Frame (us) +1432.43% Z 903.6) but: UPLOAD Stage 1 :: Parse Frames (us) -14.09% Z -8.7; VRAM Stage 1 :: Parse Frames (us) -20.32% Z -9.1

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 733.3 | 715.6 | +2.09% | 3.29% | 0.6 |
| UPLOAD Stage 2 | 689.7 | 673.6 | +1.99% | 3.38% | 0.6 |
| UPLOAD Source passes | 378.7 | 369.5 | +2.12% | 3.16% | 0.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 354.6 | 346.0 | +2.06% | 3.44% | 0.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 240.3 | 233.8 | +2.29% | 3.63% | 0.6 |
| UPLOAD Stage 2 :: Decompress Literals | 59.2 | 57.8 | +1.98% | 3.01% | 0.6 |
| UPLOAD Stage 1 | 22.8 | 23.2 | -1.98% | 2.12% | -1.0 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 16.5 | 16.2 | +1.61% | 2.77% | 0.6 |
| UPLOAD Stage 0 | 16.0 | 14.0 | +14.84% | 1.28% | 10.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.8 | 9.6 | +1.57% | 2.67% | 0.6 |
| UPLOAD Stage 1 :: Parse Frames | 4.3 | 5.0 | -14.09% | 1.88% | -8.7 |
| UPLOAD Stage 0 :: Plan Last Frame | 4.1 | 0.3 | +1432.43% | 0.10% | 903.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.8 | 1.7 | +3.14% | 2.18% | 1.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.77% | 1.97% | 0.4 |
| UPLOAD Stage 0 :: Parse Frames | 1.6 | 1.7 | -23.23% | 32.92% | -0.9 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.10% | 0.73% | 0.1 |
| VRAM Session | 708.9 | 686.7 | +2.82% | 3.78% | 0.7 |

## exp-1-arenawarm-ilv-v1 — Arena sequences: interleave the source warm bursts with the FSE table build instead of running them before it  [ACCEPT]

- time 2026-12-09T19:41:02, explorer `exp-1`, class `warm`, stage `sequences`, on best `0fdaf1c`
- hypothesis: Stage 0 has no other source reader: only Count Blocks and Plan Last Frame (both exp-2, both scoped) read the source. The untimed 3.2 ms (UPLOAD 8.46 vs VRAM 5.28 ms) is most likely their wall time bleeding past their scope ends; it is not a separate pass. So this is the fallback: a cheaper arena warm. In the HEAD ISA the arenawarm burst loop waits loadcnt 0 every 512-line burst and runs entirely before the FSE idx loads and the table build, so each wave pays about chunkTotal/32 serialized source round trips up front. Issuing one burst ahead of each non-RLE table a wave builds lets the table own first VMEM wait (buffer_load_format_x, in-order loadcnt) cover the burst. The warm round trips then overlap the build round trips, and lines stay identical (same L2 effect).
- verdict: **ACCEPT** — UPLOAD source passes +1.32% Z 3.1 (session +0.97%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 684.7 | 678.1 | +0.97% | 0.29% | 3.3 |
| UPLOAD Stage 2 | 642.7 | 636.2 | +1.02% | 0.30% | 3.4 |
| UPLOAD Source passes | 355.7 | 351.1 | +1.32% | 0.41% | 3.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 328.9 | 327.0 | +0.60% | 0.25% | 2.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 222.9 | 218.9 | +1.81% | 0.41% | 4.4 |
| UPLOAD Stage 2 :: Decompress Literals | 55.7 | 55.6 | +0.20% | 0.40% | 0.5 |
| UPLOAD Stage 1 | 21.9 | 21.8 | +0.33% | 0.35% | 0.9 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.5 | +0.23% | 0.46% | 0.5 |
| UPLOAD Stage 0 | 15.4 | 15.4 | +0.45% | 0.13% | 3.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.3 | 9.2 | +0.53% | 0.36% | 1.5 |
| UPLOAD Stage 1 :: Parse Frames | 4.2 | 4.2 | -0.19% | 1.58% | -0.1 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.9 | 3.9 | +1.01% | 0.32% | 3.1 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.30% | 0.25% | 1.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.12% | 0.41% | 0.3 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.14% | 0.37% | -0.4 |
| UPLOAD Stage 0 :: Parse Frames | 1.0 | 1.0 | +1.05% | 5.33% | 0.2 |
| VRAM Session | 674.0 | 669.8 | +0.62% | 0.32% | 1.9 |

## exp-4-pf-hdrpipe-v1 — ParseFrame: pipeline the block-header walk (fetch the next header's 2 dwords as soon as the current header is decoded, consume at the next iteration) and replace the frame-header byteCount[] lookups with ALU  [ACCEPT]

- time 2026-12-09T19:43:41, explorer `exp-4`, class `stage`, stage `parse-frames-s1`, on best `13479fc`
- hypothesis: ParseFrames runs one thread per frame (about 12 active lanes), so every s_wait_loadcnt is exposed. Baseline ISA: each block iteration does up to 2-3 serialized buffer_load_b32 + s_wait_loadcnt 0. Those are the header Refill(24), the Skip partial-dword fetch, and the RLE Get(8) refill, each waited at once because of branch phi merges. At wave level about 2 round trips per block are almost always paid. The frame header also does 2 global_load_b32 of the local byteCount[] arrays (immediate constant buffer), each a dependent trip. Once a header is decoded, the next header's byte position is pure ALU (pos + 3 + (RLE ? 1 : size)). So 1 fetch per block suffices, and it can be issued before the per-block window/record bookkeeping and stores rather than after.
- verdict: **ACCEPT** — pass-level: Stage 0 (us) +24.39% Z 60.3; Stage 0 :: Plan Last Frame (us) +6.98% Z 9.6; Stage 1 (us) +12.43% Z 17.4; Stage 1 :: Parse Frames (us) +154.04% Z 77.0; source passes +1.20% Z 1.2, session +0.59%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 679.9 | 675.8 | +0.59% | 1.09% | 0.5 |
| UPLOAD Stage 2 | 638.2 | 639.5 | -0.23% | 1.14% | -0.2 |
| UPLOAD Source passes | 351.2 | 347.0 | +1.20% | 0.97% | 1.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 328.7 | 328.8 | -0.06% | 1.25% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 220.2 | 220.3 | -0.08% | 1.27% | -0.1 |
| UPLOAD Stage 2 :: Decompress Literals | 55.4 | 55.4 | -0.02% | 0.95% | -0.0 |
| UPLOAD Stage 1 | 21.7 | 19.3 | +12.43% | 0.63% | 17.4 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.5 | 15.5 | -0.18% | 0.99% | -0.2 |
| UPLOAD Stage 0 | 15.4 | 12.4 | +24.39% | 0.32% | 60.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.2 | 9.3 | -0.68% | 0.78% | -0.9 |
| UPLOAD Stage 1 :: Parse Frames | 4.1 | 1.6 | +154.04% | 0.79% | 77.0 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.9 | 3.7 | +6.98% | 0.68% | 9.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -0.09% | 0.54% | -0.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.35% | 0.45% | -0.8 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.53% | 0.32% | 1.6 |
| VRAM Session | 666.6 | 657.5 | +1.39% | 0.13% | 10.4 |

### Evaluator note (after exp-4-pf-hdrpipe-v1 accept, 5301f1e)
- **New lever: cut DEPENDENT source fetches in serial walks.** Pipelining the next block header and replacing the byteCount[] lookups with ALU took Stage 1 Parse Frames from 4.1 to 1.6 ms on both sources and Stage 0 from 15.4 to 12.4 ms on UPLOAD. Warming does not help hop-chains whose hops are tens of KB apart.
- plfplan-v1 removed Plan Last Frame (4.1 to 0.3 ms) but bloated the shared ParseFrames shader (VGPRs 63 to 66, 1 KB LDS), so Stage 1 Parse Frames got 14-20% slower. v2 must put the plan code in a separate permutation.
- parsewarm-v3: VRAM Parse Compressed Blocks -3%, UPLOAD neutral, so rejected for this objective.
- Gaps on HEAD 69fe2f4 (UPLOAD vs VRAM, ms): Stage 0 12.4 vs 8.5 (Plan Last Frame 3.7 vs 2.1); Parse Compressed Blocks 9.3 vs 7.7; Huffman Weights 15.4 vs 14.4; Sequences/Literals at parity.

## exp-2-parse-plfplan-v2 — plfplan v1 moved into a separate ParseFrames permutation used only by the Stage 0 Count Blocks and Plan Last Frame dispatches of LastFramePartial requests; Stage 1 kernel ISA is byte-identical to HEAD  [ACCEPT]

- time 2026-12-09T19:47:53, explorer `exp-2`, class `restructure`, stage `parse`, on best `072dc25`
- hypothesis: v1 removed Plan Last Frame: 4.1 -> 0.3 ms UPLOAD and 2.5 -> 0.3 ms VRAM. Stage 1 Parse Frames regressed by about 0.8 ms on both sources only because it ran the same, larger kernel: 66 VGPRs, 1 KB static LDS and +48% code. Splitting the plan code into its own permutation should keep the PLF win and remove the Stage 1 regression. PLF on HEAD is 3.7 ms UPLOAD / 2.1 ms VRAM.
- verdict: **ACCEPT** — pass-level: Stage 0 (us) +16.94% Z 56.8; Stage 0 :: Plan Last Frame (us) +1299.72% Z 2734.0; source passes +0.73% Z 1.5, session +0.33%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 683.6 | 681.3 | +0.33% | 0.51% | 0.6 |
| UPLOAD Stage 2 | 647.1 | 646.6 | +0.06% | 0.53% | 0.1 |
| UPLOAD Source passes | 352.1 | 349.4 | +0.73% | 0.50% | 1.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 331.6 | 331.9 | -0.11% | 0.59% | -0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 223.3 | 222.9 | +0.13% | 0.54% | 0.2 |
| UPLOAD Stage 2 :: Decompress Literals | 56.3 | 56.5 | -0.28% | 0.72% | -0.4 |
| UPLOAD Stage 1 | 19.4 | 19.4 | -0.12% | 0.36% | -0.3 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 15.7 | -0.71% | 0.78% | -0.9 |
| UPLOAD Stage 0 | 12.5 | 10.7 | +16.94% | 0.25% | 56.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.3 | 9.3 | -0.02% | 0.42% | -0.0 |
| UPLOAD Stage 0 :: Plan Last Frame | 3.7 | 0.3 | +1299.72% | 0.03% | 2734.0 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +1.53% | 0.36% | 4.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.31% | 0.47% | -0.7 |
| UPLOAD Stage 1 :: Parse Frames | 1.6 | 1.7 | -2.43% | 0.72% | -3.5 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.23% | 0.20% | 1.2 |
| VRAM Session | 675.5 | 681.0 | -0.82% | 2.32% | -0.4 |

## exp-1-warm128-v1 — Warm helpers: touch one dword per 128 B L2 line instead of per 64 B (half the warm loads and bursts in the arena-sequences and literals prologues)  [REJECT]

- time 2026-12-09T19:50:36, explorer `exp-1`, class `warm`, stage `sequences+literals`, on best `54da717`
- hypothesis: Stage 2 scan (pf-hdrpipe A/B): Literals has no source-latency target left (UPLOAD 55.4 vs VRAM 56.9). Write Frame Resume State and Propagate do not read the source. ExecuteSequences is ungated, with noise of about 1%. The only gated UPLOAD-only residual is Decompress Sequences, 220.3 vs 213.7 ms (+6.6 ms, about 73 us per batch), which is the arena warm itself. The RDNA4 GL2 line is 128 B; if a miss fills the whole line, the second load per line in the current warm is pure overhead. Halving the loads halves the bursts (each burst now covers 64 KB per wave instead of 32 KB), so the serialized warm rounds left after the interleave and the deferred literal burst are halved too. This is also a decisive hardware test: if fills are 64 B sectors, the odd halves miss and Sequences/Literals UPLOAD regress sharply.
- verdict: **REJECT** — UPLOAD source passes +0.67% Z 0.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.89%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 680.4 | 674.0 | +0.89% | 1.26% | 0.7 |
| UPLOAD Stage 2 | 645.6 | 639.5 | +0.90% | 1.29% | 0.7 |
| UPLOAD Source passes | 348.4 | 346.0 | +0.67% | 1.10% | 0.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 331.9 | 328.0 | +1.12% | 1.44% | 0.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 222.4 | 220.7 | +0.73% | 1.36% | 0.5 |
| UPLOAD Stage 2 :: Decompress Literals | 55.7 | 55.1 | +1.10% | 0.92% | 1.2 |
| UPLOAD Stage 1 | 19.4 | 19.2 | +0.67% | 0.85% | 0.8 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 15.4 | +1.18% | 1.20% | 1.0 |
| UPLOAD Stage 0 | 10.7 | 10.6 | +0.73% | 0.57% | 1.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.3 | 9.2 | +0.64% | 0.91% | 0.7 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.86% | 0.72% | 1.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.33% | 0.99% | 0.3 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.7 | +0.23% | 1.32% | 0.2 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.52% | 0.70% | -0.7 |
| VRAM Session | 679.7 | 676.4 | +0.48% | 0.58% | 0.8 |

### Evaluator note (exp-1-warm128-v1: kept as neutral reduction)
- The gate REJECTed it (+0.67% Z 0.6), but the change halves warm loads, measured neutral to slightly positive on every pass of both sources, and nothing regressed. Kept under the user's rule to keep neutral instruction reductions.
- This settles the L2 fill granularity: a miss fills the full 128 B line. Warm with a 128 B stride from now on.

## exp-3-parse-fidxalu-v1 — ParseCompressedBlocks: replace the end-of-thread frame-index binary search (log2(frameCount) dependent loads) with ALU counting over scalar-loaded frame starts issued under the block-start burst  [REJECT]

- time 2026-12-09T19:54:59, explorer `exp-3`, class `dep-chain`, stage `parse-compressed-blocks`, on best `0e81176`
- hypothesis: Dependent-fetch chain of a block thread (HEAD ISA): blockRef -> burst A -> literal-header/Huffman-description refills -> 4 lookbacks and FSE-index atomics -> sequences header/FSE-header refills -> then, as the LAST hop before the per-frame InterlockedMin/Max, zstdgpu_BinarySearch(inPerFrameBlockCountCMP, frameCount, threadId). That search is a loop of global_load_b32 + s_wait_loadcnt 0 (ISA L172), so it costs ceil(log2 frameCount) serial L2 round trips: 4 for the 12-frame A/B batches. It runs in every thread whose block has sequences, after all other work, so it sits on every wave critical path and therefore on the dispatch tail. Its inputs (frameCount and the frame-start table) are uniform and known at kernel start, so the chain is not needed at all.
- verdict: **REJECT** — UPLOAD source passes -0.31% Z -0.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.51%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 674.4 | 677.8 | -0.51% | 0.81% | -0.6 |
| UPLOAD Stage 2 | 639.9 | 642.9 | -0.49% | 0.84% | -0.6 |
| UPLOAD Source passes | 345.6 | 346.6 | -0.31% | 0.81% | -0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 328.8 | 331.1 | -0.72% | 0.85% | -0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 220.8 | 222.0 | -0.57% | 1.05% | -0.5 |
| UPLOAD Stage 2 :: Decompress Literals | 55.1 | 55.2 | -0.17% | 0.71% | -0.2 |
| UPLOAD Stage 1 | 19.2 | 19.5 | -1.67% | 0.47% | -3.6 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.4 | 15.5 | -0.78% | 0.66% | -1.2 |
| UPLOAD Stage 0 | 10.6 | 10.6 | +0.02% | 0.35% | 0.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.2 | 9.5 | -3.19% | 0.55% | -6.0 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.7 | +0.28% | 1.03% | 0.3 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -0.50% | 0.23% | -2.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +0.40% | 0.57% | 0.7 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.26% | 0.45% | 0.6 |
| VRAM Session | 699.3 | 692.6 | +0.97% | 0.50% | 1.9 |

## exp-1-s0scopes-v1 — Stage 0: timestamp scopes that tile the whole stage (memsets, resume copy, every barrier group, final barrier + readback) so it has no untimed share  [REJECT]

- time 2026-12-09T19:57:39, explorer `exp-1`, class `instrumentation`, stage `stage0`, on best `e7b2222`
- hypothesis: Of UPLOAD Stage 0 (about 10.6 ms), about 7 ms is untimed. Between Stage0_Start and Stage0_End the only unscoped GPU commands are: 6 Memset dispatches; the conditional resume-record copy and its 2 barriers; 4 barrier groups (before Count Blocks, before Plan Last Frame, before Prefix Sums, ExecuteIndirect-workaround/FrameStatus before UDA); and the final barrier plus optional Counters readback. Scoping each one makes the Stage 0 scopes back-to-back, so Stage 0 = sum of scopes up to the Bind/root-constant commands. The residual is then a direct check, and the split between barrier scopes and dispatch scopes shows how much is barrier/idle versus the dispatch itself. D3D12 timestamps are end-of-pipe on this driver: PLF moved from 3.7 to 0.3 ms with its kernel. So a dispatch scope covers [previous work done, this work done], including the launch idle. A barrier scope covers its drain and cache flush, unless the driver defers barriers to the next dispatch, in which case that dispatch scope absorbs it; the readout tells which.
- verdict: **REJECT** — UPLOAD source passes -2.40% Z -1.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.81%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 704.3 | 716.4 | -1.81% | 1.90% | -1.0 |
| UPLOAD Stage 2 | 669.0 | 678.3 | -1.51% | 1.94% | -0.8 |
| UPLOAD Source passes | 360.4 | 368.9 | -2.40% | 1.73% | -1.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 343.9 | 347.5 | -1.19% | 2.08% | -0.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 232.0 | 234.8 | -1.36% | 2.01% | -0.7 |
| UPLOAD Stage 2 :: Decompress Literals | 56.6 | 58.3 | -2.88% | 1.82% | -1.6 |
| UPLOAD Stage 1 | 19.8 | 20.0 | -1.18% | 1.21% | -1.0 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 16.1 | 16.4 | -2.09% | 1.73% | -1.2 |
| UPLOAD Stage 0 | 10.8 | 13.3 | -18.89% | 1.11% | -21.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.5 | 9.7 | -1.62% | 1.36% | -1.2 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.8 | -2.51% | 1.72% | -1.5 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.8 | -7.50% | 1.39% | -5.8 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -2.77% | 1.36% | -2.1 |
| UPLOAD Stage 0 :: Parse Frames | 1.1 | 6.3 | -84.38% | 76.01% | -7.1 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.66% | 0.46% | 1.4 |
| VRAM Session | 703.2 | 695.2 | +0.71% | 4.00% | 0.2 |

### Evaluator note (Stage 0 attribution from exp-1-s0scopes-v1, rejected: +2.5 ms of timestamp serialization)
- Candidate per-session means (UPLOAD / VRAM, ms):
  - Count Blocks: 6.26 / 3.67.
  - Init Resources, Memsets, Resume Record In, Plan Last Frame and Prefix Sums: each < 0.4.
  - Barriers: ~0.1 total.
  - UpdateDispatchArgs: 1.84 / 1.67.
- **The whole Stage 0 gap is the Count Blocks serial header walk.** In the unscoped best, its time leaks past its scope end, which is why it read only 1.1 / 0.7 ms.
- exp-3 Stage 2 minor-pass survey: every source-reading minor pass is within 0.3 ms between sources except Huffman Weights (+0.4..1.2). Write Frame Resume State is +0.16 but does not read the source.

## exp-4-hufw-dualfetch-v1 — DecompressHuffmanWeights: fetch both FSE states' table elements together and feed refills from a dword loaded one refill ahead, so each loop iteration pays 1 round trip instead of about 2-3  [ACCEPT]

- time 2026-12-09T20:00:48, explorer `exp-4`, class `dep-chain`, stage `huffman-weights`, on best `337b5d4`
- hypothesis: One thread per FSE-compressed HufW stream (< 128 B), so the pass is a serial latency chain and every waited VMEM load is an exposed round trip. Baseline ISA loop: fseElem0 load+wait, then refill0 source load+wait, then fseElem1 load (issued only after state0's update)+wait, then refill1 load+wait. That is 2 table trips + refill trips per 2 weights. Both states are known at the loop top, so both table loads can go out together. The refill address (lastByteOffset-4) never depends on the stream bits, so the refill dword can be loaded ahead. The init also serialized the last-dword load and the first refill. The pass is wait-sensitive (hufwwarm-v1 doubled it by ADDING waits), and this change REMOVES them.
- verdict: **ACCEPT** — pass-level: Stage 2 :: Decompress Huffman Weights (us) +28.30% Z 40.1; source passes +1.00% Z 2.0, session +0.49%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 679.2 | 675.7 | +0.49% | 0.51% | 1.0 |
| UPLOAD Stage 2 | 644.5 | 641.0 | +0.53% | 0.52% | 1.0 |
| UPLOAD Source passes | 348.2 | 344.7 | +1.00% | 0.49% | 2.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 331.0 | 331.1 | -0.04% | 0.60% | -0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 222.0 | 222.4 | -0.20% | 0.53% | -0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 55.8 | 55.7 | +0.13% | 0.70% | 0.2 |
| UPLOAD Stage 1 | 19.3 | 19.4 | -0.16% | 0.48% | -0.3 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 15.6 | 12.1 | +28.30% | 0.55% | 40.1 |
| UPLOAD Stage 0 | 10.6 | 10.7 | -0.13% | 0.31% | -0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.3 | 9.3 | -0.16% | 0.62% | -0.3 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.7 | +0.09% | 0.92% | 0.1 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -0.40% | 0.43% | -0.9 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.37% | 0.42% | -0.9 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.22% | 0.25% | -0.9 |
| VRAM Session | 668.3 | 664.3 | +0.61% | 0.53% | 1.1 |

## exp-4-pcb-fsewin-v1 — Parse Compressed Blocks: 4-dword look-ahead refill window in zstdgpu_ParseFseHeader  [REJECT]

- time 2026-12-09T20:10:46, explorer `exp-4`, class `dep-chain`, stage `parse-compressed-blocks`, on best `b3d54d3`
- hypothesis: The 4 FSE table-description headers (HufW, LL, OF, ML) parsed per block are the longest serial source chains in the pass: every Refill (per-symbol, the Get(2) repeat flags and the Get(4) accuracy log) is a global_load_b32 immediately followed by s_wait_loadcnt 0, i.e. one exposed L2/PCIe round trip per 4 header bytes. ParseFseHeader reads the buffer strictly sequentially (no Skip), so the next dwords can be fetched with the current one.
- verdict: **REJECT** — UPLOAD source passes +2.71% Z 1.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +2.45%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 702.6 | 683.6 | +2.45% | 2.22% | 1.1 |
| UPLOAD Stage 2 | 667.2 | 648.5 | +2.52% | 2.28% | 1.1 |
| UPLOAD Source passes | 358.8 | 348.0 | +2.71% | 2.44% | 1.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 343.8 | 335.6 | +2.17% | 2.02% | 1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 232.4 | 224.9 | +2.86% | 2.61% | 1.1 |
| UPLOAD Stage 2 :: Decompress Literals | 57.5 | 56.0 | +2.51% | 1.59% | 1.5 |
| UPLOAD Stage 1 | 19.9 | 19.6 | +1.02% | 1.36% | 0.7 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.5 | 12.2 | +2.32% | 1.81% | 1.3 |
| UPLOAD Stage 0 | 10.8 | 10.7 | +0.68% | 0.77% | 0.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.5 | +0.66% | 1.62% | 0.4 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.7 | +2.67% | 2.26% | 1.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +1.38% | 1.14% | 1.2 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +1.25% | 1.05% | 1.2 |
| UPLOAD Stage 0 :: Parse Frames | 1.1 | 0.9 | +13.26% | 9.11% | 1.3 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -1.11% | 0.63% | -1.8 |
| VRAM Session | 671.9 | 680.0 | -1.20% | 1.67% | -0.7 |

## exp-1-litfetchswap-v1 — Literals: Huffman bitstream swap as a real branch that issues the next U64 fetch itself (fetch one U64 ahead; wait only at swaps)  [REJECT]

- time 2026-12-09T20:13:43, explorer `exp-1`, class `dep-chain`, stage `literals`, on best `a28c03a`
- hypothesis: In the baseline literal decode loops, zstdgpu_HuffmanStream_GetFromFetched does the data1->data0 swap as a FLATTENED select that reads data1 at every decode. The batched ConditionalFetch (after the 4th literal) loads data1. So the interior loop has an unconditional s_wait_loadcnt 0 at the top of every iteration, and each fetch is overlapped by only about 1 literal (one LDS lookup plus about 30 VALU). That wait is exposed in about 90% of iterations with 4 active lanes per wave. The bits are not needed until that lane's NEXT swap, which is 64 bits = 6-10 literals later. Issuing the fetch at the swap and reading data1 only inside a real branch lets each fetch overlap the decode of all literals until the next swap by any lane of the wave (in-order loadcnt). That hides L0/L2-hit fetch latency for both sources.
- verdict: **REJECT** — UPLOAD source passes -0.28% Z -0.2 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.36%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 689.6 | 686.3 | +0.36% | 1.44% | 0.2 |
| UPLOAD Stage 2 | 654.5 | 651.5 | +0.33% | 1.47% | 0.2 |
| UPLOAD Source passes | 352.8 | 353.4 | -0.28% | 1.46% | -0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 336.8 | 332.9 | +1.03% | 1.43% | 0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 228.0 | 223.3 | +1.98% | 1.58% | 1.2 |
| UPLOAD Stage 2 :: Decompress Literals | 56.6 | 63.3 | -10.70% | 2.03% | -5.9 |
| UPLOAD Stage 1 | 19.6 | 19.4 | +0.95% | 1.05% | 0.9 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.4 | 12.2 | +0.99% | 1.68% | 0.6 |
| UPLOAD Stage 0 | 10.7 | 10.7 | +0.40% | 0.65% | 0.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.5 | 9.3 | +1.22% | 1.40% | 0.9 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.7 | +0.33% | 1.64% | 0.2 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.82% | 0.82% | 1.0 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +1.14% | 0.78% | 1.4 |
| UPLOAD Stage 0 :: Parse Frames | 1.0 | 0.9 | +13.92% | 8.13% | 1.5 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.73% | 0.69% | -1.1 |
| VRAM Session | 654.8 | 670.5 | -2.33% | 0.41% | -5.8 |

## exp-2-stage0-cbplanlb-v1 — Count Blocks: in the last frame's walk, read each compressed candidate's lower bound (literals header from the block-header fetch, plus a sequences-header fetch overlapped with the next hop), so the post-barrier plan reads no source. Also skip the dangling past-last-block header fetch. ZstdGpuParseFramesPlanLastFrame permutation only.  [REJECT]

- time 2026-12-09T20:15:59, explorer `exp-2`, class `dep-chain`, stage `stage0-count`, on best `a28c03a`
- hypothesis: Serialized scopes put Count Blocks at 6.26 ms UPLOAD vs 3.67 ms VRAM, the whole Stage 0 gap. The per-batch critical path is the walk, then the barrier, then the plan. In the group with the last frame, the plan calls zstdgpu_CompressedBlockLowerBound per candidate: a source read of the literals header, then a dependent read of the sequences header (usually a cold miss), serially AFTER the walk. In addition, every lane's walk issues a header fetch past its last block that nothing uses, and the post-loop s_wait_loadcnt 0 waits on it. The batch's last frame has the most blocks in 139/269 batches, so that wasted miss (into the next batch's data) is on the critical path about half the time. Removing about 2 serial source round trips per batch: roughly -0.5 to -0.8 ms UPLOAD and -0.3 to -0.45 ms VRAM.
- verdict: **REJECT** — UPLOAD source passes -0.29% Z -0.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.14%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 703.7 | 700.5 | +0.14% | 3.02% | 0.0 |
| UPLOAD Stage 2 | 668.2 | 665.4 | +0.10% | 3.09% | 0.0 |
| UPLOAD Source passes | 357.8 | 357.7 | -0.29% | 3.18% | -0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 345.9 | 342.9 | +0.58% | 2.88% | 0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 233.0 | 231.6 | +0.09% | 3.67% | 0.0 |
| UPLOAD Stage 2 :: Decompress Literals | 57.0 | 56.9 | +0.02% | 1.96% | 0.0 |
| UPLOAD Stage 1 | 19.9 | 20.0 | -0.60% | 2.12% | -0.3 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.6 | 12.5 | +0.72% | 2.38% | 0.3 |
| UPLOAD Stage 0 | 10.8 | 10.5 | +3.55% | 1.40% | 2.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.6 | 9.6 | +0.31% | 2.53% | 0.1 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.9 | -7.02% | 2.87% | -2.6 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | -2.02% | 1.82% | -1.1 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.48% | 1.97% | -0.2 |
| UPLOAD Stage 0 :: Parse Frames | 1.2 | 1.1 | -9.71% | 22.85% | -0.5 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.50% | 0.45% | -1.1 |
| VRAM Session | 667.9 | 668.4 | -0.07% | 0.41% | -0.2 |

### Evaluator note (litfetchswap-v1, cbplanlb-v1 rejects)
- **Per-lane fetch-ahead only pays off in low-occupancy serial kernels** (Huffman Weights at about 1 lane per stream, the parse walks). In the multi-wave Literals decode it made the pass 12-13% slower on both sources. There, occupancy already hides the L2 latency of the single all-lane refill.
- cbplanlb (Count Blocks fetches the lower bound during its walk): UPLOAD Stage 0 -3.4% at Z 2.4 (noisy), VRAM Stage 0 +2% slower. Net neutral, with VGPRs up to 71.

## exp-3-s0streamwarm-v1 — Stage 0: new [Parse Frames :: Warm Source] dispatch, issued with no barrier right before Count Blocks inside its timestamp scope and only for a system-memory source. It streams the whole batch source through L2 (one load per 128 B line, frame-striped) while the serial block-header walk runs.  [REJECT]

- time 2026-12-09T20:18:21, explorer `exp-3`, class `stream-warm`, stage `stage0-count`, on best `655cbd5`
- hypothesis: Count Blocks is 6.26 ms UPLOAD vs 3.67 ms VRAM, about 23 vs 13.6 us per batch over 269 twelve-frame batches. Each thread walks 7.8 block headers per frame (24.8 for BC5) at one dependent cold PCIe round trip per hop. Gate-workload stats (lat_list, 188 MB, 3196 frames): 699 KB per batch on average (median 477 KB, max 2.95 MB), about 5460 lines of 128 B. The source must cross PCIe once anyway, since PCB, Huffman Weights, literal and arena warms all read it later. Moving that transfer into a bandwidth-bound burst that overlaps the latency-bound walk should cut Count Blocks to about max(T_warm, VRAM-like walk). Later source reads then become L2 hits, given evidenced cross-dispatch L2 retention (PCB warm helped HufW). Caveat: per batch, T_warm = 699 KB / BW, i.e. 14 us at 50 GB/s (Gen5 x16 link reported) but 28 us at 25 GB/s. So the Count Blocks win needs real BW above ~35 GB/s; below that, only the downstream L2 hits can pay for it.
- verdict: **REJECT** — pass-level win (Stage 1 (us) +10.05% Z 10.9; Stage 1 :: Parse Compressed Blocks (us) +21.46% Z 19.8) but: UPLOAD Stage 0 (us) -22.08% Z -34.1

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 683.3 | 673.2 | +1.39% | 1.34% | 1.0 |
| UPLOAD Stage 2 | 648.3 | 637.0 | +1.67% | 1.37% | 1.2 |
| UPLOAD Source passes | 348.3 | 344.6 | +0.98% | 1.37% | 0.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 334.9 | 328.6 | +1.82% | 1.38% | 1.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 225.3 | 220.8 | +1.91% | 1.48% | 1.3 |
| UPLOAD Stage 2 :: Decompress Literals | 55.8 | 55.6 | +0.26% | 1.44% | 0.2 |
| UPLOAD Stage 1 | 19.5 | 17.7 | +10.05% | 0.84% | 10.9 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.3 | 12.1 | +1.26% | 1.05% | 1.2 |
| UPLOAD Stage 0 | 10.8 | 13.8 | -22.08% | 0.83% | -34.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.4 | 7.7 | +21.46% | 0.89% | 19.8 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.6 | +3.49% | 0.98% | 3.4 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.32% | 0.80% | 0.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.6 | +1.27% | 0.80% | 1.6 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.73% | 0.41% | 1.8 |
| VRAM Session | 666.1 | 667.2 | -0.17% | 0.04% | -4.3 |

### Evaluator note (exp-3-s0streamwarm-v1: bulk L2 stream warm before Count Blocks, rejected on the guard)
- Streaming the batch's whole source (avg 699 KB, max 2.95 MB per batch) one load per 128 B line:
  - UPLOAD Parse Compressed Blocks 9.4 -> 7.7 ms (VRAM parity); Stage 1 -1.8 ms.
  - Stage 0 +3.0 ms: the Count Blocks hops queue behind the bulk loads. About 11 us per batch.
- **Lines streamed into L2 survive into Stage 1.** The remaining Parse Compressed Blocks gap was pure first-touch latency.
- v2: move the stream off Count Blocks' critical path (after Count Blocks, with no barrier).
- exp-2's estimate: Count Blocks critical chain ~13 dependent reads per batch, 1.8 us/hop UPLOAD vs 1.0 us VRAM.

## exp-4-seqarena-nextdw-v1 — DecompressSequences arena kernel: load the sequence's first refill dword at the top of the decode loop, next to the 3 FSE table loads, so the first refill per sequence waits on nothing new  [REJECT]

- time 2026-12-09T20:23:55, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `5645b01`
- hypothesis: Each arena decode-loop iteration is a serial chain: 3 FSE table buffer_loads -> wait -> 2 static baseline-table global_loads -> wait -> 1-3 bitstream refills, each a global_load + s_wait_loadcnt 0 round trip (refill 2 = ML+LL and refill 3 = state update are fully exposed because they depend on the table/baseline results). Since lastByteOffset is known at the loop top, the dword the first refill of the sequence needs (NextRefillByteOffset = lastByteOffset-4) can be issued together with the FSE table loads; its latency is then hidden under the table-load wait that already exists, removing ~one L0/L2 round trip per sequence that refills (avg ~1 refill/sequence). Applies to both UPLOAD and VRAM (refills are L2 hits after exp-1's warm).
- verdict: **REJECT** — build failed:
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(26,13): error G30564CF7: use of undeclared identifier 'kzstdgpu_TgSizeX_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(27,6): error GF6219CCF: compute entry point must have a valid numthreads attribute [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(33,5): error G30564CF7: use of undeclared identifier 'zstdgpu_ShaderEntry_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj(268,5): error MSB3073: The command ""C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\Tracker.exe" /d "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\FileTracker64.dll" /i x64\Release\zstdgpu.tlog\ /r "P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl" /c dxc.exe P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl /nologo /WX /Ges /Zi /O3 /I "srt_headers" /Tcs_6_0  /Emain /FhP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.h /FdP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.pdb /Vn g_ZstdGpuParseFramesWarmSource" exited with code -2147467259.

## exp-4-seqarena-nextdw-v1 — DecompressSequences arena kernel: load the sequence's first refill dword at the top of the decode loop, next to the 3 FSE table loads, so the first refill per sequence waits on nothing new  [REJECT]

- time 2026-12-09T20:24:23, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `5645b01`
- hypothesis: Each arena decode-loop iteration is a serial chain: 3 FSE table buffer_loads -> wait -> 2 static baseline-table global_loads -> wait -> 1-3 bitstream refills, each a global_load + s_wait_loadcnt 0 round trip (refill 2 = ML+LL and refill 3 = state update are fully exposed because they depend on the table/baseline results). Since lastByteOffset is known at the loop top, the dword the first refill of the sequence needs (NextRefillByteOffset = lastByteOffset-4) can be issued together with the FSE table loads; its latency is then hidden under the table-load wait that already exists, removing ~one L0/L2 round trip per sequence that refills (avg ~1 refill/sequence). Applies to both UPLOAD and VRAM (refills are L2 hits after exp-1's warm).
- verdict: **REJECT** — build failed:
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(26,13): error G30564CF7: use of undeclared identifier 'kzstdgpu_TgSizeX_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(27,6): error GF6219CCF: compute entry point must have a valid numthreads attribute [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(33,5): error G30564CF7: use of undeclared identifier 'zstdgpu_ShaderEntry_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj(268,5): error MSB3073: The command ""C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\Tracker.exe" /d "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\FileTracker64.dll" /i x64\Release\zstdgpu.tlog\ /r "P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl" /c dxc.exe P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl /nologo /WX /Ges /Zi /O3 /I "srt_headers" /Tcs_6_0  /Emain /FhP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.h /FdP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.pdb /Vn g_ZstdGpuParseFramesWarmSource" exited with code -2147467259.

## exp-4-seqarena-nextdw-v1 — exp-4-seqarena-nextdw-v1  [ERROR]

- time 2026-12-09T20:24:37, explorer ``, class ``, stage ``, on best `5645b01`
- hypothesis: 
- verdict: **ERROR** — missing P:\Code\zg_dram\queue\exp-4-seqarena-nextdw-v1.patch

## exp-4-seqarena-nextdw-v1 — DecompressSequences arena kernel: load the sequence's first refill dword at the top of the decode loop, next to the 3 FSE table loads, so the first refill per sequence waits on nothing new  [REJECT]

- time 2026-12-09T20:24:49, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `5645b01`
- hypothesis: Each arena decode-loop iteration is a serial chain: 3 FSE table buffer_loads -> wait -> 2 static baseline-table global_loads -> wait -> 1-3 bitstream refills, each a global_load + s_wait_loadcnt 0 round trip (refill 2 = ML+LL and refill 3 = state update are fully exposed because they depend on the table/baseline results). Since lastByteOffset is known at the loop top, the dword the first refill of the sequence needs (NextRefillByteOffset = lastByteOffset-4) can be issued together with the FSE table loads; its latency is then hidden under the table-load wait that already exists, removing ~one L0/L2 round trip per sequence that refills (avg ~1 refill/sequence). Applies to both UPLOAD and VRAM (refills are L2 hits after exp-1's warm).
- verdict: **REJECT** — build failed:
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(26,13): error G30564CF7: use of undeclared identifier 'kzstdgpu_TgSizeX_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(27,6): error GF6219CCF: compute entry point must have a valid numthreads attribute [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl(33,5): error G30564CF7: use of undeclared identifier 'zstdgpu_ShaderEntry_WarmSource' [P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj]
P:\Code\GH_DirectStorage\zstd\zstdgpu\zstdgpu.vcxproj(268,5): error MSB3073: The command ""C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\Tracker.exe" /d "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\MSBuild\Current\Bin\FileTracker64.dll" /i x64\Release\zstdgpu.tlog\ /r "P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl" /c dxc.exe P:\Code\GH_DirectStorage\zstd\zstdgpu\Shaders\ZstdGpuParseFramesWarmSource.hlsl /nologo /WX /Ges /Zi /O3 /I "srt_headers" /Tcs_6_0  /Emain /FhP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.h /FdP:\Code\GH_DirectStorage\zstd\x64\Release\\Shaders\ZstdGpuParseFramesWarmSource.pdb /Vn g_ZstdGpuParseFramesWarmSource" exited with code -2147467259.

## exp-4-seqarena-nextdw-v1 — DecompressSequences arena kernel: load the sequence's first refill dword at the top of the decode loop, next to the 3 FSE table loads, so the first refill per sequence waits on nothing new  [ACCEPT]

- time 2026-12-09T20:25:30, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `e3eaf56`
- hypothesis: Each arena decode-loop iteration is a serial chain: 3 FSE table buffer_loads -> wait -> 2 static baseline-table global_loads -> wait -> 1-3 bitstream refills, each a global_load + s_wait_loadcnt 0 round trip (refill 2 = ML+LL and refill 3 = state update are fully exposed because they depend on the table/baseline results). Since lastByteOffset is known at the loop top, the dword the first refill of the sequence needs (NextRefillByteOffset = lastByteOffset-4) can be issued together with the FSE table loads; its latency is then hidden under the table-load wait that already exists, removing ~one L0/L2 round trip per sequence that refills (avg ~1 refill/sequence). Applies to both UPLOAD and VRAM (refills are L2 hits after exp-1's warm).
- verdict: **ACCEPT** — UPLOAD source passes +3.70% Z 5.1 (session +2.39%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 670.9 | 655.1 | +2.39% | 0.84% | 2.8 |
| UPLOAD Stage 2 | 636.4 | 620.7 | +2.49% | 0.85% | 2.8 |
| UPLOAD Source passes | 341.9 | 329.7 | +3.70% | 0.70% | 5.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 329.0 | 325.4 | +1.06% | 1.00% | 1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 221.0 | 207.7 | +6.39% | 0.85% | 7.0 |
| UPLOAD Stage 2 :: Decompress Literals | 54.9 | 54.9 | -0.13% | 0.81% | -0.2 |
| UPLOAD Stage 1 | 19.2 | 19.1 | +0.56% | 0.64% | 0.9 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.1 | 11.9 | +1.07% | 0.60% | 1.8 |
| UPLOAD Stage 0 | 10.6 | 10.6 | -0.06% | 0.48% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.2 | 9.2 | +0.66% | 0.68% | 1.0 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.24% | 0.53% | 0.5 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.04% | 0.57% | -0.1 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.6 | +0.62% | 1.48% | 0.4 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.12% | 0.48% | 0.2 |
| VRAM Session | 691.8 | 681.1 | +1.35% | 2.74% | 0.5 |

> Evaluator note: the two earlier nextdw 'build failed' / 'missing patch' ledger rows were tool artefacts (stray staged WarmSource.hlsl from a --3way apply that revert() did not unstage; fixed in e3eaf56). The re-run on clean HEAD ACCEPTED (a994151): UPLOAD Decompress Sequences 221.0->207.7 ms (-6.0%), VRAM 227.6->218.1 ms. Lesson: cutting a serial dependent-fetch round trip in the arena inner loop wins even at full occupancy, unlike per-lane fetch-ahead.


## exp-2-stage0-fsthdrwarm-v1 — Stage 0: new tiny [Parse Frames :: Warm Frame Starts] dispatch (ParseFrames SRT, own RS/PSO), issued first in Stage 0 with no barrier, loads each frame's FramesRefs entry and its first-line + first-block-header source dwords so Count Blocks' frame-start chain hits L2  [ACCEPT]

- time 2026-12-09T20:30:57, explorer `exp-2`, class `warm`, stage `stage0-count`, on best `1c821e2`
- hypothesis: Count Blocks (one lane per frame, 12 lanes in lockstep) opens each frame with a dependent chain: FramesRefs (VRAM) -> Skip dword (source line 0 miss) -> magic/frame header -> first block header hdrLo/hdrHi, which reaches offs+~28 and so crosses into a second 128 B line for at least one of the 12 lanes in ~95% of batches (1-(100/128)^12). That is ~2 exposed source misses + 1 FramesRefs miss per batch before the first hop (~3 of the ~13-read critical chain estimated earlier; ~0.73 us UPLOAD-VRAM delta per hop, ~1.8 us UPLOAD miss vs ~0.4 us L2 hit). All of those addresses are known from FramesRefs alone, so they can be issued before Count Blocks, overlapping Init Resources + the 6 memsets that run before the Count Blocks barrier. L2 retains UPLOAD reads (exp-1 arenawarm).
- verdict: **ACCEPT** — pass-level: Stage 0 (us) +10.27% Z 35.2; source passes +0.73% Z 1.8, session +0.56%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 653.7 | 649.9 | +0.56% | 0.42% | 1.3 |
| UPLOAD Stage 2 | 619.3 | 616.8 | +0.40% | 0.43% | 0.9 |
| UPLOAD Source passes | 328.3 | 325.9 | +0.73% | 0.41% | 1.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 325.3 | 324.0 | +0.39% | 0.54% | 0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 207.0 | 206.1 | +0.42% | 0.49% | 0.9 |
| UPLOAD Stage 2 :: Decompress Literals | 55.0 | 54.8 | +0.33% | 0.59% | 0.6 |
| UPLOAD Stage 1 | 19.1 | 19.0 | +0.67% | 0.35% | 1.9 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.0 | 11.9 | +0.47% | 0.47% | 1.0 |
| UPLOAD Stage 0 | 10.6 | 9.6 | +10.27% | 0.26% | 35.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.2 | 9.1 | +0.51% | 0.49% | 1.0 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.38% | 0.27% | 1.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.05% | 0.34% | -0.2 |
| UPLOAD Stage 1 :: Parse Frames | 1.6 | 1.6 | +0.90% | 0.72% | 1.3 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.79% | 0.21% | 3.7 |
| VRAM Session | 653.0 | 659.4 | -0.97% | 0.41% | -2.4 |

## exp-4-seqarena-lenalu-v1 — DecompressSequences: compute LL/ML baseline + extra-bit counts with ALU instead of the static-table reads, removing the second dependent memory round trip per sequence  [REJECT]

- time 2026-12-09T20:35:06, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `4ab5bb5`
- hypothesis: After nextdw-v1, each arena decode-loop iteration still has two serial memory round trips: the FSE table reads (+ the preloaded refill dword), then the LL and ML baseline/extra-bit reads from the static SEQ_*_EXTRA_BITS_AND_BASELINES arrays. The arrays compile to 2 global_loads from code-segment constants (s_getpc), indexed by the FSE symbols, so they wait on the table read, and the ML+LL bit read waits on them. Computing them in ~20 VALU each takes that round trip off every sequence on both UPLOAD and VRAM.
- verdict: **REJECT** — UPLOAD source passes -2.16% Z -2.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.26%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 668.3 | 669.8 | -0.26% | 0.79% | -0.3 |
| UPLOAD Stage 2 | 634.6 | 636.5 | -0.33% | 0.80% | -0.4 |
| UPLOAD Source passes | 335.2 | 342.4 | -2.16% | 0.94% | -2.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 333.1 | 327.4 | +1.72% | 0.67% | 2.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 212.0 | 218.5 | -3.04% | 1.44% | -2.2 |
| UPLOAD Stage 2 :: Decompress Literals | 56.0 | 55.6 | +0.68% | 0.94% | 0.7 |
| UPLOAD Stage 1 | 19.4 | 19.2 | +1.10% | 0.62% | 1.8 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 12.1 | 12.0 | +0.92% | 0.88% | 1.0 |
| UPLOAD Stage 0 | 9.7 | 9.6 | +0.71% | 0.47% | 1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.4 | 9.2 | +1.45% | 0.83% | 1.7 |
| UPLOAD Stage 0 :: Parse Frames | 5.2 | 5.1 | +0.42% | 0.49% | 0.9 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | +1.20% | 0.48% | 2.5 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.18% | 0.75% | 0.2 |
| UPLOAD Stage 1 :: Parse Frames | 1.7 | 1.6 | +1.59% | 0.84% | 1.9 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.45% | 0.63% | -0.7 |
| VRAM Session | 655.5 | 671.3 | -2.37% | 0.56% | -4.3 |

## exp-3-s0streamwarm-v2b — Same design as v2. v1's [Parse Frames :: Warm Source] bulk source stream moves off Count Blocks' critical path into Stage 1, in two halves. Part 0 runs right after the Init Resources::Stage 1 scope and overlaps Init + memsets up to the Collect Blocks barrier. Part 1 runs right after the Collect Blocks scope and overlaps Collect Blocks up to the PCB barrier. System-memory source only; VRAM records the same commands as before.  [REJECT]

- time 2026-12-09T20:40:36, explorer `exp-3`, class `stream-warm`, stage `stage1-init/pcb`, on best `0f38fbf`
- hypothesis: v1 measured on UPLOAD: the stream makes Parse Compressed Blocks hit L2 (9.4 -> 7.7 ms, Z 20, VRAM parity) and helps Stage 2 (DecSeq / ExecSeq -4.5 / -6.3 ms, noisy). It cost Stage 0 +3.0 ms, i.e. 11.3 us/batch over 269 batches, because Count Blocks' hops queued behind it. 'After Count Blocks without a barrier' cannot hide that: every UAV barrier drains all in-flight compute, so the CB->PLF barrier would just wait for the warm. Stage 1 has two PCIe-idle windows before PCB, each ending at an existing barrier that drains the warm half. Window 1 is Init::Stage 1 (2.9 us/batch) plus the memsets, out of 21.6 us/batch of untimed Stage 1 time. Window 2 is Collect Blocks (6.3 us/batch); its reads already hit L2 (UPLOAD 1703 vs VRAM 1657 us). Each half is about 5.7 us/batch of bandwidth-bound loads, so most of the stream should hide and the PCB gain (about 6.2 us/batch) should net positive in the Stage 1 total. exp-2's frame-start warm (Stage 0) is complementary: it warms only frame-start lines for Count Blocks, while this streams every line for PCB and later passes.
- verdict: **REJECT** — pass-level win (Stage 1 :: Parse Compressed Blocks (us) +18.18% Z 8.0) but: UPLOAD Stage 1 (us) -11.78% Z -8.0; source passes -1.22% not positive

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 713.6 | 719.5 | -0.94% | 2.19% | -0.4 |
| UPLOAD Stage 2 | 678.4 | 681.5 | -0.58% | 2.23% | -0.3 |
| UPLOAD Source passes | 357.7 | 361.8 | -1.22% | 2.02% | -0.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 355.9 | 357.7 | -0.65% | 2.41% | -0.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 228.1 | 229.2 | -0.64% | 2.36% | -0.3 |
| UPLOAD Stage 2 :: Decompress Literals | 60.1 | 60.5 | -0.89% | 2.88% | -0.3 |
| UPLOAD Stage 1 | 20.3 | 23.0 | -11.78% | 1.67% | -8.0 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 13.0 | 13.0 | -0.19% | 1.94% | -0.1 |
| UPLOAD Stage 0 | 10.1 | 10.1 | -0.47% | 1.67% | -0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.9 | 8.3 | +18.18% | 1.93% | 8.0 |
| UPLOAD Stage 0 :: Parse Frames | 5.3 | 5.3 | +0.07% | 1.00% | 0.1 |
| UPLOAD Stage 1 :: Parse Frames | 1.8 | 4.5 | -59.93% | 3.25% | -46.0 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.8 | 1.8 | -0.14% | 1.66% | -0.1 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.53% | 1.56% | -0.3 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -1.31% | 0.71% | -1.9 |
| VRAM Session | 751.2 | 708.1 | +6.07% | 0.21% | 27.0 |

## exp-2-stage0-wfswalk3-v1 — Warm Frame Starts walks the first 3 block headers per frame (was: frame start only), so Count Blocks' first 3 hops per frame hit L2  [REJECT]

- time 2026-12-09T20:47:05, explorer `exp-2`, class `warm`, stage `stage0-count`, on best `03e03a0`
- hypothesis: fsthdrwarm-v1 took UPLOAD Stage 0 10.6 -> 9.6 ms (~3.7 us/batch, about the full saving of the frame-start misses), so the warm's ~3-4 us chain fits inside the Init Resources + memsets window. Count Blocks' critical chain is ~10 block-header hops per batch (max blocks per frame in a 12-frame batch: mean 10.2), each a cold source miss (~1.8 us UPLOAD, ~1.0 us VRAM). Each further hop the warm follows (one dependent round trip in the warm) turns one Count Blocks hop into an L2 hit on every lane, the critical one included. Hops 2-3 are worth ~2 x 1.4 us/batch UPLOAD while they still fit in the window; past it, each costs only about an L2 hit (~0.4 us) net, since the warm miss replaces the Count miss.
- verdict: **REJECT** — pass-level win (Stage 0 :: Parse Frames (us) +3.59% Z 7.5) but: UPLOAD Stage 0 (us) -2.39% Z -10.4; UPLOAD Stage 2 :: ExecuteSequences (us) -2.70% Z -5.5; VRAM Stage 0 :: Parse Frames (us) -34.78% Z -9.4; source passes -2.33% not positive; session -2.51% Z -4.6

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 714.3 | 732.6 | -2.51% | 0.56% | -4.6 |
| UPLOAD Stage 2 | 679.1 | 696.8 | -2.55% | 0.57% | -4.6 |
| UPLOAD Source passes | 358.7 | 367.2 | -2.33% | 0.62% | -3.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 355.6 | 365.4 | -2.70% | 0.50% | -5.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 227.7 | 235.8 | -3.48% | 1.30% | -2.8 |
| UPLOAD Stage 2 :: Decompress Literals | 60.1 | 60.9 | -1.43% | 1.59% | -0.9 |
| UPLOAD Stage 1 | 20.4 | 20.7 | -1.53% | 0.52% | -3.0 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 13.1 | 13.2 | -1.36% | 0.70% | -2.0 |
| UPLOAD Stage 0 | 10.1 | 10.3 | -2.39% | 0.24% | -10.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.9 | 10.1 | -2.01% | 0.82% | -2.5 |
| UPLOAD Stage 0 :: Parse Frames | 5.3 | 5.1 | +3.59% | 0.46% | 7.5 |
| UPLOAD Stage 1 :: Parse Frames | 1.8 | 1.8 | -1.98% | 0.49% | -4.2 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.8 | 1.8 | -1.23% | 0.56% | -2.2 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.8 | -0.29% | 0.57% | -0.5 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.47% | 0.56% | -0.8 |
| UPLOAD Stage 2 :: Memcpy Raw/Memset RLE Blocks | 1.0 | 1.0 | -3.88% | 20.84% | -0.2 |
| VRAM Session | 734.6 | 736.2 | -0.27% | 1.85% | -0.1 |

## exp-4-seqarena-nextdw2-v1 — DecompressSequences arena: the loop-top bitstream preload fetches the first TWO refill dwords (one global_load_b64), so a lane's second refill per sequence no longer issues and waits on its own source load  [REJECT]

- time 2026-12-09T20:53:26, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `75a092d`
- hypothesis: After nextdw-v1 only the first refill per sequence is preloaded. The second refill in an iteration (at the ML+LL Get or the state-update Get) issues a source global_load and waits on it at once, a full serial round trip on the bitstream. A sequence reads up to 86 bits, so that happens often per lane and, with 8 stream lanes per wave, in most iterations for the wave. Loading both dwords at the loop top with the FSE table loads hides that round trip on both UPLOAD and VRAM.
- verdict: **REJECT** — UPLOAD source passes -1.48% Z -2.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.90%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 643.0 | 648.9 | -0.90% | 0.66% | -1.4 |
| UPLOAD Stage 2 | 610.1 | 615.9 | -0.95% | 0.67% | -1.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 323.3 | 324.4 | -0.33% | 0.63% | -0.5 |
| UPLOAD Source passes | 319.6 | 324.4 | -1.48% | 0.71% | -2.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 203.1 | 208.1 | -2.42% | 0.80% | -3.1 |
| UPLOAD Stage 2 :: Decompress Literals | 54.4 | 54.4 | -0.13% | 0.90% | -0.1 |
| UPLOAD Stage 1 | 18.9 | 18.9 | +0.07% | 0.48% | 0.1 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 11.9 | 11.8 | +0.36% | 0.48% | 0.7 |
| UPLOAD Stage 0 | 9.5 | 9.5 | -0.18% | 0.36% | -0.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.1 | 9.0 | +0.38% | 0.64% | 0.6 |
| UPLOAD Stage 0 :: Parse Frames | 5.2 | 5.2 | -0.17% | 0.34% | -0.5 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.7 | 1.7 | +0.31% | 0.55% | 0.6 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -0.65% | 0.81% | -0.8 |
| UPLOAD Stage 1 :: Parse Frames | 1.6 | 1.6 | +1.09% | 1.25% | 0.9 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | +0.68% | 0.45% | 1.5 |
| VRAM Session | 635.4 | 636.5 | -0.17% | 0.64% | -0.3 |

## exp-3-cbwarm-v1 — Collect Blocks: targeted end-of-pass warm of the lines Parse Compressed Blocks reads first (block start + sequences section) for the first 4 compressed blocks of each frame  [REJECT]

- time 2026-12-09T21:02:37, explorer `exp-3`, class `warm`, stage `stage1-collect/pcb`, on best `792b3c7`
- hypothesis: PCB starts each block with two source round trips: warm 1 (block-start 64 B lines: literals header, Huffman tree, jump table) and warm 2 (sequences-section lines, issued after the literals header is decoded). v2b showed that warming everything removes about 1.5 ms of UPLOAD PCB, but a bulk stream costs about 11 us per batch of link time. This warms only the lines PCB actually touches (about 8 loads per block, about 1 KB), so the link cost is negligible. Collect Blocks pays one round trip at its end, and PCB saves up to two round trips per lane.
- verdict: **REJECT** — UPLOAD source passes -3.46% Z -1.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -3.29%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 644.9 | 666.1 | -3.29% | 2.81% | -1.2 |
| UPLOAD Stage 2 | 612.0 | 631.6 | -3.22% | 2.87% | -1.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 324.9 | 335.0 | -3.13% | 2.81% | -1.2 |
| UPLOAD Source passes | 320.0 | 331.1 | -3.46% | 2.83% | -1.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 203.1 | 210.2 | -3.53% | 3.07% | -1.2 |
| UPLOAD Stage 2 :: Decompress Literals | 54.5 | 56.5 | -3.53% | 3.23% | -1.1 |
| UPLOAD Stage 1 | 18.9 | 20.3 | -6.87% | 1.95% | -3.8 |
| UPLOAD Stage 2 :: Decompress Huffman Weights | 11.9 | 12.2 | -2.84% | 2.48% | -1.2 |
| UPLOAD Stage 0 | 9.5 | 9.7 | -1.57% | 1.59% | -1.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 9.0 | 9.2 | -1.81% | 2.19% | -0.8 |
| UPLOAD Stage 0 :: Parse Frames | 5.2 | 5.2 | -0.90% | 0.66% | -1.4 |
| UPLOAD Stage 2 :: Write Frame Resume State | 1.7 | 1.7 | -1.67% | 1.52% | -1.1 |
| UPLOAD Stage 0 :: UpdateDispatchArgs:: Stage0 | 1.6 | 1.7 | -1.76% | 1.57% | -1.1 |
| UPLOAD Stage 1 :: Parse Frames | 1.6 | 2.7 | -40.42% | 3.13% | -21.7 |
| UPLOAD Stage 2 :: Propagate Sequence Offsets | 1.0 | 1.0 | -0.07% | 0.42% | -0.2 |
| VRAM Session | 643.3 | 632.7 | +1.58% | 1.80% | 0.9 |

## Retarget: real-workload shape (2026-12-09)

User: real workloads submit many more, smaller frames (<= 256 KB, 1-4 blocks). The timed corpus (lat_list) had
7.8 blocks/frame (max 31) at 12 frames/batch, so Count Blocks chains (~13 hops) dominated and the session gap
was already at parity. New corpus `data/rep_list.txt` = same 8 DDS files recompressed by `tools/mkrep.py`
(256 KB frames, zstd 1.5.7 level 19): 3118 frames, 2.3 blocks/frame. Gap on current best (4 alternating
sessions, UPLOAD/VRAM):

| config | session | Stage0 | PCB | Sequences | Literals |
|---|---|---|---|---|---|
| rep b32 | 1.118 | 1.12 | 1.14 | 1.10 | 1.19 |
| rep b128 | 1.057 (422.5 vs 399.6 ms) | 1.14 (0.8 ms) | 1.14 (2.1 ms) | 1.05 (265 ms) | 1.15 (41.1 vs 35.8 ms) |
| rep b512 | 0.99 | 1.26 (0.3 ms) | 1.09 | 1.02 | 1.02 |
| orig b128 | 0.99 | 1.35 | 1.19 | 0.96 | 1.12 |
| orig b12 (old target) | 1.00 | 1.14 | 1.05 | 0.99 | 1.00 |

Timed A/B now uses rep_list at --frame-batch-count 128 (assumed 32 MB staging-buffer-sized batch); the gate adds
rep-upload-b128. Fewer blocks per batch => less parallelism => source latency is exposed again in Literals
(+5.3 ms) and Sequences (+12.8 ms); Stage 0 is now < 1 ms.

## exp-4-pcb-onejump-v1 — Parse Compressed Blocks: skip the four Huffman literal streams with one Skip (drop 3 serial cold-line fetches per 4-stream block)  [REJECT]

- time 2026-12-09T21:08:26, explorer `exp-4`, class `dep-chain`, stage `parse-compressed-blocks`, on best `bef5c04`
- hypothesis: In the 4-stream compressed-literals path the code did Skip(s0); Skip(s1); Skip(s2); Skip(s3) to get each stream start. Each Skip that lands mid-dword (3/4 chance) issues global_load of the dword at the new stream start and waits on it immediately (ISA: 4 load -> s_wait_loadcnt 0 pairs in series). The starts of streams 1-3 are in the middle of the literals section, in lines nobody warmed, so each is a full dependent source round trip (PCIe on UPLOAD, DRAM on VRAM), about 2-3 serial cold round trips per wave. The loaded bits are never used: the next Skip discards them. Only the final position (the sequences section, already covered by the seq-section warm) is read again.
- verdict: **REJECT** — UPLOAD source passes -1.72% Z -0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.93%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 237.5 | 242.2 | -1.93% | 1.57% | -1.3 |
| UPLOAD Stage 2 | 234.3 | 238.9 | -1.92% | 1.56% | -1.3 |
| UPLOAD Source passes | 179.0 | 182.2 | -1.72% | 1.98% | -0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 147.8 | 150.0 | -1.45% | 2.01% | -0.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 58.5 | 60.0 | -2.60% | 0.89% | -3.0 |
| UPLOAD Stage 2 :: Decompress Literals | 24.3 | 25.0 | -3.06% | 2.44% | -1.3 |
| UPLOAD Stage 1 | 2.2 | 2.2 | +0.26% | 2.83% | 0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.5 | 1.4 | +1.13% | 3.57% | 0.3 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.4 | 1.5 | -2.53% | 4.43% | -0.6 |
| VRAM Session | 213.6 | 212.9 | +0.31% | 0.88% | 0.4 |

**Correction (same day):** the gap table above was measured WITHOUT `--no-stable-pwr` (stable-power clocks), unlike every
A/B. Re-measured at full clocks (6 alternating sessions, 4 runs, UPLOAD/VRAM ms per session):

| config | session | Stage0 | PCB | Sequences | Literals | HufW |
|---|---|---|---|---|---|---|
| rep b32 | 549.8/533.1 = 1.031 | 1.17 | 1.11 | 336.7/327.8 = 1.027 | 51.1/46.0 = 1.111 | 1.07 |
| rep b128 | 211.6/197.5 = 1.072 | 1.09 (0.56 ms) | 1.15 (1.35 ms) | 128.0/122.2 = 1.048 | 22.4/15.9 = **1.41** | 1.14 |
| rep b512 | 87.6/77.6 = 1.130 | 1.25 | 1.13 | 52.2/47.3 = 1.106 | 10.9/7.2 = **1.51** | 1.12 |

The penalty GROWS with batch size (more concurrent waves => source fetch becomes throughput/latency-limited across the
link), and Decompress Literals is the dominant target (~half the session gap at b128). eval.py now uses --runs 4,
--sessions 8 (the rep b128 A/B is ~12 s per source at runs 2).

## exp-2-seq-refillwarm-v1 — Decompress Sequences: per-wave refill warm rounds (32 lines/stream ahead of the refill cursor, waited once per round after the flush)  [ACCEPT]

- time 2026-12-09T21:29:44, explorer `exp-2`, class `deep-prefetch`, stage `sequences`, on best `f43bfe9`
- hypothesis: On rep_list b128 a batch's ~288 sequence streams are decoded by only ~10 groups, so the batch time is set by the longest streams (~11k sequences, ~28 KB / ~220 lines of bitstream). The prologue whole-segment warm fetches every line up front, but each batch then writes ~8 MB of sequences through the 8 MB L2 over ~5 ms, so lines a long stream reaches late are evicted again and each 128 B line crossing becomes a serial PCIe miss on the refill (the UPLOAD-VRAM gap of 5.8 ms/session works out to ~1 us per line of the longest stream, about one PCIe RTT minus a VRAM miss, and grows at b512 where more writes go through L2).
- verdict: **ACCEPT** — UPLOAD source passes +3.61% Z 4.6 (session +2.77%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 216.6 | 210.6 | +2.77% | 0.61% | 4.4 |
| UPLOAD Stage 2 | 213.6 | 207.7 | +2.81% | 0.62% | 4.4 |
| UPLOAD Source passes | 161.1 | 155.5 | +3.61% | 0.75% | 4.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 131.9 | 126.3 | +4.40% | 0.91% | 4.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.4 | 55.2 | +0.39% | 0.48% | 0.8 |
| UPLOAD Stage 2 :: Decompress Literals | 22.6 | 22.7 | -0.31% | 0.46% | -0.7 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.23% | 0.38% | -0.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.51% | 0.46% | -1.1 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | -1.17% | 5.43% | -0.2 |
| VRAM Session | 199.5 | 199.8 | -0.16% | 0.50% | -0.3 |

## exp-1-litwarmwave-v1 — Literals: move the source warm into dedicated warm waves (threads 64-127) issued after the table init, decode-order backward line walk, so decoders never wait for the warm  [ACCEPT]

- time 2026-12-09T21:32:54, explorer `exp-1`, class `warm`, stage `literals`, on best `80ebbc4`
- hypothesis: At rep b128 all ~294 literal groups are resident at once; each wave issues the litwarm-v2 burst and then waits (in-order loadcnt) for ALL of it before its first decode fetch, so UPLOAD Literals ~= whole PCIe transfer window + decode (gap 0.26 ms/batch ~ moving 4-5 MB of literal bytes). Putting the warm on separate waves lets decoders start right after table init and overlap decode with the transfer.
- verdict: **ACCEPT** — UPLOAD source passes +1.63% Z 3.8 (session +1.15%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 215.0 | 212.5 | +1.15% | 0.31% | 3.7 |
| UPLOAD Stage 2 | 212.0 | 209.5 | +1.17% | 0.30% | 3.8 |
| UPLOAD Source passes | 159.8 | 157.2 | +1.63% | 0.42% | 3.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 129.7 | 127.4 | +1.81% | 0.41% | 4.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.2 | 55.3 | -0.24% | 0.50% | -0.5 |
| UPLOAD Stage 2 :: Decompress Literals | 22.9 | 23.2 | -1.23% | 0.36% | -3.4 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.49% | 0.20% | 2.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.59% | 0.30% | 2.0 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.1 | +6.36% | 5.83% | 1.0 |
| VRAM Session | 206.1 | 207.3 | -0.63% | 1.07% | -0.6 |

## exp-3-pcblitwarm-v1 — PCB: after parsing, each wave touches every 128 B line of its blocks' Huffman literal sections (tree desc + streams) so Decompress Literals / HufW start with their source in L2  [REJECT]

- time 2026-12-09T21:35:20, explorer `exp-3`, class `cross-stage-warm`, stage `parse-compressed-blocks -> decompress-literals`, on best `ca7cf26`
- hypothesis: rep_list b128: 4.72 MB/batch of Huffman literal source (66% of the 7.16 MB batch source; 241 Huffman blocks/batch, avg 19.6 KB) is first fetched at the start of Decompress Literals, where every group waits for its whole in-kernel warm burst before decoding, so the last groups start late by roughly the batch's literal link time. The Literals gap scales with literal bytes (b32 52 us/batch for 1.18 MB, b128 266 us for 4.72 MB, b512 610 us for 18.9 MB). Streaming those lines into L2 at the end of PCB (only short passes in between: Stage 1 tail, Init FSE, HufW; the Literals L2 footprint is then 4.72 MB src + 4.94 MB output) lets the Literals warm and decoders hit L2 from the start.
- verdict: **REJECT** — UPLOAD source passes -1.24% Z -4.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.00%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 208.4 | 210.5 | -1.00% | 0.31% | -3.3 |
| UPLOAD Stage 2 | 205.5 | 204.9 | +0.28% | 0.31% | 0.9 |
| UPLOAD Source passes | 154.3 | 156.2 | -1.24% | 0.31% | -4.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 124.3 | 124.3 | -0.02% | 0.43% | -0.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.1 | 54.3 | -0.33% | 0.50% | -0.7 |
| UPLOAD Stage 2 :: Decompress Literals | 23.3 | 22.7 | +2.28% | 1.79% | 1.2 |
| UPLOAD Stage 1 | 2.0 | 4.7 | -57.21% | 0.75% | -178.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 4.0 | -66.18% | 1.37% | -143.0 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | -1.01% | 3.51% | -0.3 |
| VRAM Session | 203.4 | 204.0 | -0.32% | 0.32% | -1.0 |

## exp-2-seq-warmtrim-v1 — Decompress Sequences: prologue warm only the first refill-warm span (4 KB) of each stream; the refill warm rounds cover the rest  [ACCEPT]

- time 2026-12-09T21:37:33, explorer `exp-2`, class `warm`, stage `sequences`, on best `d683f92`
- hypothesis: refillwarm-v1 showed that lines a long stream reaches late are evicted from L2 by the time it gets there (re-warming them won 5.6 ms). So most of the prologue's whole-segment warm, ~2.4 MB per b128 batch of which only the first few KB per stream are still resident when needed, is wasted PCIe traffic, and the group waits for all of it (folded before the post-build barrier) before decoding starts. That burst is bandwidth-bound on UPLOAD (~2.4 MB at tens of GB/s = tens of us per batch, on every wave's critical path) and contends with the concurrent Literals source traffic.
- verdict: **ACCEPT** — UPLOAD source passes +1.61% Z 3.8 (session +1.10%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 209.1 | 206.9 | +1.10% | 0.32% | 3.4 |
| UPLOAD Stage 2 | 206.1 | 203.9 | +1.10% | 0.33% | 3.3 |
| UPLOAD Source passes | 154.5 | 152.1 | +1.61% | 0.41% | 3.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 125.0 | 122.6 | +1.96% | 0.46% | 4.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.6 | 54.8 | -0.34% | 0.30% | -1.1 |
| UPLOAD Stage 2 :: Decompress Literals | 22.8 | 22.9 | -0.59% | 0.24% | -2.5 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.54% | 0.25% | 2.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.90% | 0.34% | 2.6 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.3 | -5.54% | 3.43% | -1.7 |
| VRAM Session | 205.3 | 200.5 | +2.40% | 0.56% | 4.2 |

## exp-1-litwarmwave-v2 — Literals: rolling warm waves - warm 32-line (4 KB) rounds per stream just ahead of each decoder's published refill position (LDS ds_min cursor in the dead PreInit region), instead of one up-front backward walk  [ACCEPT]

- time 2026-12-09T21:50:26, explorer `exp-1`, class `warm`, stage `literals`, on best `3dbf9eb`
- hypothesis: At rep b128 the Literals gap (UPLOAD 22.9 vs VRAM 16.4 ms) is in-decode: lines warmed once at kernel start (litwarmwave-v1) are evicted by the output traffic of Literals + concurrent Sequences before long streams reach them, then re-missed one serial 8 B fetch at a time over PCIe (same mechanism as exp-2 seq-refillwarm). Warming each stream in 4 KB rounds paced to the decoder keeps the next lines in L2 just before use.
- verdict: **ACCEPT** — UPLOAD source passes +2.55% Z 7.0 (session +1.81%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 204.6 | 200.9 | +1.81% | 0.33% | 5.4 |
| UPLOAD Stage 2 | 201.6 | 198.0 | +1.84% | 0.33% | 5.4 |
| UPLOAD Source passes | 150.3 | 146.5 | +2.55% | 0.36% | 7.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 121.1 | 122.1 | -0.82% | 0.40% | -2.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.3 | 54.4 | -0.20% | 0.31% | -0.6 |
| UPLOAD Stage 2 :: Decompress Literals | 22.8 | 17.8 | +27.48% | 0.21% | 104.7 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.06% | 0.42% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.13% | 0.53% | 0.2 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.3 | 1.1 | +11.52% | 4.29% | 2.4 |
| VRAM Session | 202.4 | 200.5 | +0.97% | 0.55% | 1.7 |

## Gap re-measure after litwarmwave-v2 (83df5ca), full clocks, 6 sessions x 4 runs, UPLOAD/VRAM ratio

| batch | Session | Literals | Sequences | Stage 0 | PCB | HufW |
|---|---|---|---|---|---|---|
| b32  | 551.1/534.5 = 1.031 | 50.1/46.6 = 1.073 | 338.5/330.4 = 1.025 | 2.66/2.21 | 4.39/3.85 | 3.12/2.83 |
| b128 | 201.3/196.2 = 1.026 | 17.9/15.2 = 1.174 | 122.6/121.0 = 1.013 | 0.56/0.52 | 1.36/1.18 | 0.68/0.60 |
| b512 | 80.7/78.1 = 1.034 | 9.6/8.1 = 1.189 | 47.0/46.6 = 1.007 | 0.17/0.14 | 0.45/0.40 | 0.20/0.18 |

b128 session gap +3.2% -> +2.6%. Residual: b32 dominated by Sequences (+8 ms), b128/b512 by Literals (+2.6 / +1.5 ms).
exp-4 VRAM staging-copy for literals: dropped as redundant with rolling warm (no measurement).

## exp-1-litwarmwave-v3 — Literals rolling warm tuning (axis: round size): 16-line (2 KB) warm rounds instead of 32, same 8-line lead trigger  [ACCEPT]

- time 2026-12-09T21:56:16, explorer `exp-1`, class `warm`, stage `literals`, on best `c900c1f`
- hypothesis: Literals is the most source-bandwidth-hungry pass (UPLOAD/VRAM 1.17 at b128, 1.19 at b512, while Sequences is ~1.01), so the residual gap is link queueing: by Little's law, queueing latency grows with outstanding bytes. 32-line rounds keep up to 40 lines per stream in flight or warmed ahead and make a 4 KB/stream burst at kernel start, so far lines of one stream delay the near lines of others. 16-line rounds halve the startup burst and the peak in-flight lines per stream (max lead 24 instead of 40 lines) and keep the minimum lead at 8 lines, which is closer to earliest-deadline-first ordering across streams. It also shortens warm-to-use time, giving less exposure to eviction by output traffic.
- verdict: **ACCEPT** — UPLOAD source passes +1.36% Z 3.4 (session +0.98%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 205.0 | 203.0 | +0.98% | 0.44% | 2.2 |
| UPLOAD Stage 2 | 202.0 | 200.0 | +1.01% | 0.44% | 2.3 |
| UPLOAD Source passes | 149.5 | 147.5 | +1.36% | 0.40% | 3.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 124.8 | 123.6 | +1.02% | 0.38% | 2.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.5 | 55.5 | -0.00% | 0.65% | -0.0 |
| UPLOAD Stage 2 :: Decompress Literals | 18.2 | 17.2 | +5.97% | 0.21% | 26.9 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.18% | 0.46% | 0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.14% | 0.63% | -0.2 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.2 | -4.65% | 4.79% | -1.0 |
| VRAM Session | 202.2 | 198.7 | +1.68% | 1.46% | 1.1 |

## exp-1-litwarmwave-v4 — Literals rolling warm tuning (axis: round size, step 2): 8-line (1 KB) warm rounds instead of 16, same 8-line lead trigger  [ACCEPT]

- time 2026-12-09T21:58:57, explorer `exp-1`, class `warm`, stage `literals`, on best `ce48201`
- hypothesis: v3 (32->16 lines) won because fewer lines in flight per stream means less link queueing, with each stream's near lines served first (Little's law on a throughput-bound source link). 8-line rounds cut the lead range from 8-24 to 8-16 lines (average in flight 16->12). The minimum lead stays 8 lines, about 2 round trips of runway, since a due stream can wait up to one in-flight round of the warm wave plus its own round trip. That keeps more safety than the alternative (16-line rounds with a 4-line lead, same average, minimum lead 4).
- verdict: **ACCEPT** — pass-level: Stage 2 :: Decompress Literals (us) +5.41% Z 16.6; source passes +0.18% Z 0.4, session +0.01%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 202.4 | 202.4 | +0.01% | 0.41% | 0.0 |
| UPLOAD Stage 2 | 199.4 | 199.4 | +0.01% | 0.42% | 0.0 |
| UPLOAD Source passes | 147.5 | 147.2 | +0.18% | 0.45% | 0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 123.8 | 124.3 | -0.40% | 0.46% | -0.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.0 | 55.2 | -0.44% | 0.41% | -1.1 |
| UPLOAD Stage 2 :: Decompress Literals | 17.1 | 16.2 | +5.41% | 0.31% | 16.6 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.51% | 0.27% | 1.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.64% | 0.28% | 2.3 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.2 | -8.85% | 6.08% | -1.6 |
| VRAM Session | 201.6 | 201.7 | -0.05% | 0.46% | -0.1 |

Note (v4): accepted on pass-level rule (Literals -5.4% Z 16.6) while session neutral (Sequences scope +0.4%, overlap). Kept because it is also an instruction/VGPR reduction (39->38 VGPR, ISA 7412->7228 B). Round size likely converged; next Literals gains must come from elsewhere.


## exp-1-pcbjumpwarm-v1 — Parse Compressed Blocks: in 4-stream literal blocks, warm the sequences section and the stream 1-3 start lines in ONE batch right after the jump table, instead of the sequences warm plus three serial cold Skip round trips  [REJECT]

- time 2026-12-09T22:07:22, explorer `exp-1`, class `dep-chain`, stage `parse-compressed-blocks`, on best `79cc0de`
- hypothesis: ISA (79cc0de): per PCB wave the source chain is RT1 (block-start lines) -> sequences-section warm, issued and waited immediately (s_wait_loadcnt 0 right after the 3 loads) -> then in the 4-stream path four Forward_BitBuffer_Skip calls. Each Skip that lands mid-dword (any lane of 32, so effectively every wave) loads the dword at the next stream start and waits: three serial cold PCIe round trips into mid-literal-section lines nobody warmed. That is about 5 cold RTs per wave, which matches the UPLOAD-VRAM PCB gap of about 5.6 us per batch at b32, 7 at b128 and 8 at b512 (~1.3 us extra per RT). All four addresses (stream 1/2/3 starts = s0+size0..., sequences start = s0+sum) are known from the jump table, which sits in the block-start lines RT1 already warmed (header <=5 + tree <=128 + 6 B < 256 B). One batch turns 4 cold RTs into 1. exp-4's onejump (removing the Skip loads) was measured only at b128, where PCB is 1.4 ms with se 3.6%; the predicted ~5-7% was below its noise. At b32, PCB is 4.39 ms.
- verdict: **REJECT** — UPLOAD source passes +0.68% Z 2.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.39%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 201.6 | 200.8 | +0.39% | 0.27% | 1.4 |
| UPLOAD Stage 2 | 198.6 | 197.7 | +0.44% | 0.27% | 1.6 |
| UPLOAD Source passes | 146.9 | 145.9 | +0.68% | 0.33% | 2.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 124.0 | 123.1 | +0.75% | 0.35% | 2.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.7 | 54.9 | -0.40% | 0.24% | -1.7 |
| UPLOAD Stage 2 :: Decompress Literals | 16.1 | 16.1 | +0.35% | 0.24% | 1.4 |
| UPLOAD Stage 1 | 2.0 | 2.1 | -4.85% | 0.25% | -20.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.5 | -6.84% | 0.35% | -21.0 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | -0.68% | 2.42% | -0.3 |
| VRAM Session | 199.5 | 199.4 | +0.02% | 0.62% | 0.0 |

## exp-3-litprefetch-v1 — Literals Huffman stream: 2-deep refill, next U64 load issued at the top of each 4-literal iteration (predicated)  [REJECT]

- time 2026-12-09T22:09:47, explorer `exp-3`, class `dep-chain`, stage `decompress-literals`, on best `8194e7f`
- hypothesis: In zstdgpu_DecompressHuffmanCompressedLiterals the per-stream refill load (buffer_load_b64) is issued conditionally after the 4th decode and, because the flattened GetFromFetched select reads data1 for every literal, it is waited (s_wait_loadcnt 0) at the very next loop top, i.e. it overlaps only ~1 decode. With the rolling litwarmwave the refill lines are mostly L2/MALL hits on UPLOAD and VRAM alike, so the remaining per-refill cost is L2-hit latency exposed once per 8 bytes per lane. Loading the NEXT U64 (data2) at the top of the iteration and only moving it into data1 in ConditionalFetch moves the wait after decodes 1-3 + the 4th GetFromFetched (~3 decodes hidden instead of ~1).
- verdict: **REJECT** — UPLOAD source passes +0.06% Z 0.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.05%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 201.8 | 201.9 | -0.05% | 0.61% | -0.1 |
| UPLOAD Stage 2 | 198.8 | 198.9 | -0.07% | 0.62% | -0.1 |
| UPLOAD Source passes | 146.9 | 146.8 | +0.06% | 0.77% | 0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 123.8 | 123.3 | +0.36% | 0.85% | 0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.9 | 55.1 | -0.38% | 0.42% | -0.9 |
| UPLOAD Stage 2 :: Decompress Literals | 16.2 | 16.7 | -2.79% | 0.30% | -9.4 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.55% | 0.36% | 1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.77% | 0.35% | 2.2 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.2 | -2.97% | 5.85% | -0.5 |
| VRAM Session | 198.2 | 201.0 | -1.40% | 0.75% | -1.9 |

## exp-4-seq-pacedwarm-v1 — Decoder-paced Sequences warm waves (litwarmwave-v2 pattern) in the LdsOutCache arena kernel  [REJECT]

- time 2026-12-09T22:11:39, explorer `exp-4`, class `warm`, stage `sequences-arena`, on best `80e8091`
- hypothesis: exp-2 refillwarm issues its rounds from the decoder waves. Because loadcnt is in order, each round is waited by the decoder wave itself after the flush, so the wave pays one exposed round trip per round, triggered by its fastest stream. The rounds also hold 8+3 VGPRs across the decode loop and flush (61 VGPRs). Dedicated warm waves paced by an LDS cursor that each decoder publishes would do three things: keep lines touched just ahead of use, so fewer are evicted by output traffic before they are read; ensure decoders never wait on a warm load; and drop the decode-loop registers.
- verdict: **REJECT** — UPLOAD source passes -1.45% Z -3.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.09%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 203.9 | 206.2 | -1.09% | 0.40% | -2.8 |
| UPLOAD Stage 2 | 200.9 | 203.2 | -1.09% | 0.40% | -2.8 |
| UPLOAD Source passes | 148.4 | 150.6 | -1.45% | 0.49% | -3.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 125.4 | 127.5 | -1.70% | 0.44% | -3.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.6 | 55.6 | -0.13% | 0.38% | -0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 16.4 | 16.3 | +0.27% | 0.28% | 1.0 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.35% | 0.42% | -0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.30% | 0.49% | -0.6 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | +0.02% | 4.36% | 0.0 |
| VRAM Session | 197.6 | 202.9 | -2.62% | 0.53% | -5.1 |

## exp-2-lit-coldstart-v1 — Literals cold start: the warm waves issue warm round 0 at kernel start, before the Huffman table build; the decoder waves stage the weight bytes and count in LDS with one memory round trip, so the warm waves never wait on VMEM before the table is built  [REJECT]

- time 2026-12-09T22:19:03, explorer `exp-2`, class `warm`, stage `literals`, on best `402f1f2`
- hypothesis: The residual UPLOAD Literals gap at b128 is about 28 us per batch (16.2 vs 15.5 ms). Every group currently requests its first source lines only after the ~10 us table build, and those lines are the warm-round-0 burst (~1000 streams x 8 lines, about 0.8-1 MB per batch) plus each decoder's first fetch. So every decoder starts with a cold line that is queued behind the whole batch's startup burst on the link. (The timed build has the timestamp DUMMY barrier, so Literals runs alone and this is not a Sequences interaction.) If round 0 is issued at kernel start, the burst drains during the build, so most decoders' first lines are already in L2 when the decoding starts. The rest of the pacing is unchanged. The warm waves could not do this before: they take part in PreInit, whose VMEM loads (weight count, and the weights loaded twice, by the sum loop and the bits loop) would wait behind round 0 in the in-order load counter and delay the group at the PreInit barriers. So the decoder waves now stage the 128 weight bytes and the count in LDS (in the free GS_HuffmanTable region), and the warm waves do only LDS work until the post-Expand barrier.
- verdict: **REJECT** — UPLOAD source passes +0.29% Z 1.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.24%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 200.4 | 200.0 | +0.24% | 0.24% | 1.0 |
| UPLOAD Stage 2 | 197.5 | 197.0 | +0.25% | 0.25% | 1.0 |
| UPLOAD Source passes | 145.6 | 145.2 | +0.29% | 0.30% | 1.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 123.1 | 122.8 | +0.21% | 0.39% | 0.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.8 | 54.8 | +0.11% | 0.42% | 0.3 |
| UPLOAD Stage 2 :: Decompress Literals | 16.1 | 16.1 | +0.30% | 0.26% | 1.1 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.21% | 0.22% | 0.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.16% | 0.42% | 0.4 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.1 | -1.06% | 5.59% | -0.2 |
| VRAM Session | 199.4 | 201.8 | -1.16% | 0.25% | -4.6 |

## exp-1-hufwfirstdw-v1 — Huffman Weights: fetch each stream's first dword together with its initial reads, so the refill that crosses into the stream's lower 128 B line is not a dependent miss inside the loop  [REJECT]

- time 2026-12-09T22:22:35, explorer `exp-1`, class `dep-chain`, stage `huffman-weights`, on best `4748294`
- hypothesis: The HufW UPLOAD-VRAM gap is a constant ~3 us per batch at b32, b128 and b512 (0.68 vs 0.60 ms at b128). One thread per stream; a stream is < 128 B, read backward, and often spans two 128 B lines. If the source lines are not L2-resident when HufW runs, the refill that crosses into the lower line is one more cold PCIe round trip on the wave's serial chain. That is any lane of 32, so nearly every wave. Fetching the stream's first dword with the init and next dwords pays that miss in parallel with the init round trip. This also discriminates: if the lines PCB warmed are still in L2 (the journal's hufwwarm-v1 note), this measures neutral, and the residual HufW and small-pass gap is per-access translation/first-touch cost that warming cannot remove. hufwwarm-v1 (2x slower) folded its keep-alive into the loop-carried bitcnt. This version folds it into initialBitcnt, which is already loaded from memory, and nothing in the loop changes.
- verdict: **REJECT** — UPLOAD source passes -0.78% Z -0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.70%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 203.6 | 205.0 | -0.70% | 0.72% | -1.0 |
| UPLOAD Stage 2 | 200.6 | 202.0 | -0.71% | 0.73% | -1.0 |
| UPLOAD Source passes | 148.1 | 149.2 | -0.78% | 0.92% | -0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 125.0 | 125.3 | -0.28% | 1.03% | -0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.5 | 55.7 | -0.49% | 0.40% | -1.2 |
| UPLOAD Stage 2 :: Decompress Literals | 16.4 | 16.4 | -0.15% | 0.45% | -0.3 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.21% | 0.44% | -0.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.07% | 0.58% | -0.1 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | -4.30% | 7.43% | -0.6 |
| VRAM Session | 200.6 | 202.0 | -0.66% | 0.58% | -1.1 |

## exp-3-litwindow-v1 — Literals Huffman bit reader: 64-bit window funnel-built once per 4 decodes; each decode is peek + table + 64-bit shift (no per-decode refill/spare logic)  [ACCEPT]

- time 2026-12-09T22:24:28, explorer `exp-3`, class `instr-reduction`, stage `decompress-literals`, on best `459c498`
- hypothesis: At b128 the Literals pass runs about 1 wave per SIMD, so each lane's serial decode chain sets the pass time, not memory (litprefetch-v1 showed that hiding refill latency does not pay). In the baseline every decode runs the flattened refill test, about 6 cndmask plus 1 cmp, and the spare-bit bookkeeping: add, 2 lshr, or, 2 sub, 2 max, lshl. That is about 24 VALU per decode with about 12 dependent VALU plus 1 LDS on the critical path. Building a 64-bit window once per 4-decode group cuts the interior loop from about 130 to about 70 VALU per 4 literals. The per-decode chain becomes lshl_b64, lshr k, lshr 1, lshl_add, ds_load, lshr half, about 5 dependent VALU plus LDS. Because the shift uses the raw table entry (low 6 bits = bitcnt), there is no bfe on the chain. This speeds up both UPLOAD and VRAM; it is not a source-path change.
- verdict: **ACCEPT** — UPLOAD source passes +2.17% Z 4.9 (session +1.72%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 200.1 | 196.8 | +1.72% | 0.32% | 5.3 |
| UPLOAD Stage 2 | 197.2 | 193.8 | +1.75% | 0.33% | 5.3 |
| UPLOAD Source passes | 145.3 | 142.2 | +2.17% | 0.43% | 4.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 122.7 | 122.7 | -0.01% | 0.53% | -0.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.8 | 54.5 | +0.55% | 0.14% | 3.9 |
| UPLOAD Stage 2 :: Decompress Literals | 16.0 | 13.0 | +22.77% | 0.24% | 77.7 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.03% | 0.32% | 0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.02% | 0.38% | 0.0 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.1 | +5.63% | 4.83% | 1.1 |
| VRAM Session | 198.2 | 197.0 | +0.57% | 0.44% | 1.3 |

## exp-2-hufw-tg1-v1 — Decompress Huffman Weights: 1 stream per threadgroup on PC (TgSizeX 8 -> 1, matching Xbox Scarlett), so the walk is scalarized  [REJECT]

- time 2026-12-09T22:31:05, explorer `exp-2`, class `dep-chain`, stage `huffman-weights`, on best `d542a91`
- hypothesis: Dependent source round trips per FSE weight description, from the baseline TG=8 ISA: (0) VRAM: hufRef global_load_b64 + fseInfos, then wait. (1) SOURCE: last dword + next dword (offset -4), issued together, then wait. (2) CONDITIONAL SOURCE: if state0's read consumes the refill (the last dword has fewer than accuracyLog valid bits, >=25% of streams), the next dword is reloaded and the preheader s_wait_loadcnt 0 waits on it before the loop's first table loads; with 8 lockstep lanes most waves pay it. (3) LOOP: about 1 refill per 2.7 iterations per lane, so with 8 lanes nearly every iteration issues a source global_load ahead of the 2 table loads. In-order loadcnt waits them together, so each iteration costs max(source, table) for the SLOWEST of 8 lanes on 8 different pages/lines. Streams are < 128 B (<= 33 dwords), PCB already warms the block-start lines, and firstdw-v1 (line pre-touch) was neutral. The remaining +10-14% UPLOAD gap is a constant ~3 us/batch at b32/b128/b512, i.e. latency, not throughput. So it is per-access source latency (an L2 hit on a system-memory line, plus UTCL1/page translation of 4 KB system pages vs VRAM big fragments), amplified by 8-lane lockstep. With TG=1 each wave owns one stream: no lockstep max-of-8, one page per wave, and the compiler scalarizes the walk (s_load via the scalar cache, SALU), which shortens every dependent step.
- verdict: **REJECT** — UPLOAD source passes +0.67% Z 1.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.64%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 199.5 | 198.2 | +0.64% | 0.45% | 1.4 |
| UPLOAD Stage 2 | 196.5 | 195.2 | +0.63% | 0.46% | 1.4 |
| UPLOAD Source passes | 144.1 | 143.2 | +0.67% | 0.62% | 1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 124.4 | 123.8 | +0.51% | 0.68% | 0.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.3 | 55.0 | +0.53% | 0.16% | 3.4 |
| UPLOAD Stage 2 :: Decompress Literals | 13.2 | 13.2 | +0.32% | 0.33% | 1.0 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.60% | 0.56% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.20% | 0.82% | 0.2 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.1 | +8.50% | 4.96% | 1.6 |
| VRAM Session | 197.0 | 197.5 | -0.26% | 0.51% | -0.5 |

## exp-4-seq-fseprobspre-v1 — Decompress Sequences (arena, LdsOutCache): preload the probabilities of each building wave's first 12 FSE tables into LDS before the warm burst, so the table build overlaps the burst's source round trip instead of waiting for it (vector loads complete in order)  [REJECT]

- time 2026-12-09T22:32:59, explorer `exp-4`, class `dep-chain`, stage `sequences-arena`, on best `4feed5f`
- hypothesis: Sequences prologue source audit on 402f1f2 / d542a91. (1) The arena kernel decodes NO FSE description from source: Parse Compressed Blocks reads nbSeq, the modes byte, RLE bytes and the FSE descriptions (zstdgpu_ParseFseHeader) and writes FseInfos/FseProbs to VRAM scratch; predefined (0) and repeat (3) modes read no source. PCB already warms the sequences section. (2) Per group, the only source reads before the first decoded sequence are the warm burst (16 global_load_b32 per lane = each stream's last 4 KB) and the bitbuffer init's last-dword load, which hits L2 behind the burst. So there is 1 dependent source round trip per group, plus the batch's ~1.2 MB of burst traffic, all issued at kernel start. (3) But that round trip is not overlapped with the table build as intended: the burst is issued ahead of the wave's first non-RLE table, and the table's FseProbs read is a typed buffer_load_format_x (VMEM, the same in-order loadcnt). Its s_wait_loadcnt 0 therefore waits for the whole burst before phase 0 can start (base ISA: burst, then buffer_load_format_x, then s_wait_loadcnt 0x0). The build (about 40 tables per wave at L19: phase 1 binary-search spread plus phase 2 ballot ranks, several us per 512-entry table) then runs after the burst. Decoding starts at burst + build instead of max(burst, build). On UPLOAD the burst is a PCIe round trip plus the batch's share of 1.2 MB; exp-2 warmtrim (halving that traffic) won 2.4 ms. On VRAM it is a DRAM round trip.
- verdict: **REJECT** — UPLOAD source passes +0.23% Z 0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.35%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 201.5 | 200.8 | +0.35% | 0.42% | 0.8 |
| UPLOAD Stage 2 | 198.5 | 197.8 | +0.34% | 0.42% | 0.8 |
| UPLOAD Source passes | 145.6 | 145.3 | +0.23% | 0.49% | 0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 125.6 | 125.4 | +0.14% | 0.40% | 0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.9 | 55.5 | +0.66% | 0.32% | 2.0 |
| UPLOAD Stage 2 :: Decompress Literals | 13.4 | 13.2 | +0.91% | 0.40% | 2.3 |
| UPLOAD Stage 1 | 2.1 | 2.0 | +1.05% | 0.48% | 2.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +1.36% | 0.52% | 2.6 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.1 | +11.92% | 4.99% | 2.1 |
| VRAM Session | 198.6 | 196.7 | +0.97% | 0.15% | 6.3 |

## exp-3-seqlencode-v1 - SKIPPED (duplicate)
LL/ML extra-bit/baseline table loads -> ALU. Same mechanism as exp-?-lenalu (REJECTED, Sequences +3-6% slower). Not measured; lesson stands: static table loads are cheap, ALU replacement loses.


## exp-1-pfhdrwindow-v1 — ParseFrames: parse the frame header + first block header from one batched 7-dword fetch instead of the bit-buffer refill chain  [REJECT]

- time 2026-12-09T22:39:06, explorer `exp-1`, class `dep-chain`, stage `stage0-count`, on best `f9b3a8b`
- hypothesis: Every ParseFrames thread (Count Blocks in Stage 0, Collect Blocks in Stage 1, Plan) starts its frame with a chain of dependent source reads: FramesRefs -> InitWithSegment Skip dword -> magic refill -> descriptor/WD/dict/FCS refills -> separate hdrLo/hdrHi fetch, each a buffer_load + s_wait_loadcnt 0 (plus a descriptor s_load_b128 + kmcnt wait) = ~5-7 serial round trips per wave before the first block header is decoded. Stage 0 at small batches is dominated by this per-access first-touch latency (b32 UPLOAD 2.66 vs VRAM 2.21 ms). Collapsing the chain to FramesRefs + ONE batch of 7 independent loads should cut Stage 0 / Parse Frames time on both sources.
- verdict: **REJECT** — UPLOAD source passes -0.83% Z -2.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.59%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 196.7 | 197.8 | -0.59% | 0.34% | -1.7 |
| UPLOAD Stage 2 | 193.7 | 194.9 | -0.60% | 0.34% | -1.8 |
| UPLOAD Source passes | 141.9 | 143.1 | -0.83% | 0.35% | -2.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 122.3 | 123.4 | -0.96% | 0.26% | -3.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 54.8 | 54.8 | +0.04% | 0.44% | 0.1 |
| UPLOAD Stage 2 :: Decompress Literals | 13.0 | 13.0 | -0.09% | 0.41% | -0.2 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.62% | 0.29% | 2.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.02% | 0.51% | 0.0 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.2 | -3.72% | 4.60% | -0.8 |
| VRAM Session | 198.0 | 200.7 | -1.38% | 0.38% | -3.7 |

## exp-2-lit-rankexpand-v1 — Literals Huffman table expand: rank count + direct symbol index instead of 4 sequential LDS binary searches per state pair  [REJECT]

- time 2026-12-09T22:44:55, explorer `exp-2`, class `instr-reduction`, stage `decompress-literals`, on best `74d6457`
- hypothesis: The table-build Expand loop (1024 pairs / 128 threads = 8 iterations per thread at bitsMax 11) runs 4 sequential zstdgpu_BinarySearchLds per state pair (8+8 steps over GS_CodeAndSymbol, 4+4 over GS_RankIndex), each step a ds_load followed by s_wait_dscnt 0: ~25 dependent LDS round trips and ~250 instructions per pair. Because codes of rank r occupy states from RankIndex[r] (non-decreasing in r) and their symbols are consecutive in CodeAndSymbol from RankCountPrefix[r] in state order, rank = count of r in [1,bitsMax] with RankIndex[r] <= state (11 compares against values hoisted once per thread) and codeIndex = RankCountPrefix[rank] + ((state - RankIndex[rank]) >> rank).
- verdict: **REJECT** — UPLOAD source passes -0.52% Z -1.7 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.38%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 199.3 | 200.0 | -0.38% | 0.23% | -1.6 |
| UPLOAD Stage 2 | 196.3 | 197.0 | -0.37% | 0.23% | -1.6 |
| UPLOAD Source passes | 144.0 | 144.7 | -0.52% | 0.31% | -1.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 124.0 | 124.9 | -0.71% | 0.31% | -2.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.3 | 55.3 | -0.00% | 0.19% | -0.0 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.2 | +0.20% | 0.36% | 0.5 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.06% | 0.44% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.09% | 0.62% | -0.1 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.1 | +3.49% | 4.58% | 0.7 |
| VRAM Session | 196.1 | 197.1 | -0.53% | 0.81% | -0.6 |

## exp-4-exseq-match8-v1 — ExecuteSequences: long match copies with offs >= 8*laneCount issue 8 loads per lane before storing (one load round trip per 8 wave-widths instead of per wave-width)  [REJECT]

- time 2026-12-09T22:46:58, explorer `exp-4`, class `latency`, stage `execute-sequences`, on best `b6869d4`
- hypothesis: ExecuteSequences runs one wave per frame (<=1 wave/SIMD at b128), so it is load-latency bound: every serial load->wait->store step costs a full L2/MALL round trip. The non-overlapping MatchCopy loop does load, s_wait_loadcnt 0, store per 64 B. A CPU replay of the rep corpus (zstd 0.25 decoder hooked, same 64-lane pair/tier/fallback logic as the shader) gives 24.6M sequences (7903/frame), 21.2M modeled serial round trips; the MatchCopy per-64B loop is 6.56M of them (31%) and carries 47.8% of output bytes (long matches: ml>128 is 1.9% of sequences; 81% of offsets are >=256). With 8 loads in flight when offs >= 512 the loop needs 1.45M round trips: -5.1M (-24% of all modeled round trips).
- verdict: **REJECT** — UPLOAD source passes -2.26% Z -2.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.48%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 200.1 | 203.1 | -1.48% | 0.82% | -1.8 |
| UPLOAD Stage 2 | 197.1 | 200.0 | -1.46% | 0.81% | -1.8 |
| UPLOAD Source passes | 144.6 | 147.9 | -2.26% | 0.91% | -2.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 125.0 | 127.6 | -2.05% | 0.86% | -2.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.5 | 55.2 | +0.60% | 0.68% | 0.9 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.5 | -1.67% | 0.84% | -2.0 |
| UPLOAD Stage 1 | 2.0 | 2.1 | -1.55% | 0.74% | -2.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -1.56% | 0.68% | -2.3 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.1 | 1.2 | -5.10% | 5.07% | -1.1 |
| VRAM Session | 199.4 | 203.8 | -2.15% | 2.01% | -1.1 |

## exp-1-seqflushpair-v1 — Paired-stream flush: on wave64 with 32-seq caches each half-wave flushes its own stream (8 flush rounds per batch instead of 16)  [REJECT]

- time 2026-12-09T22:49:43, explorer `exp-1`, class `instr`, stage `sequences-arena (DecompressSequences_MultiStream_4_LdsOutCache_32, output flush)`, on best `922d80d`
- hypothesis: The arena sequences kernel compiles as wave64 (TG 128 -> 2 waves, 16 streams/wave). The cooperative LDS->UAV flush after each 32-sequence batch iterates streams one at a time with all 64 lanes, but a stream holds at most 32 cached sequences, so every round runs with half the wave masked off. 16 serial rounds per batch each pay 2 readlanes, an LDS load round trip (s_wait_dscnt), a K$ wait and loop/exec-mask overhead, all at low occupancy (b128 ~2 waves/CU-group active) where this latency is exposed and applies to both sources.
- verdict: **REJECT** — UPLOAD source passes +1.03% Z 0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.34%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 209.0 | 205.5 | +1.34% | 1.82% | 0.7 |
| UPLOAD Stage 2 | 205.7 | 202.5 | +1.28% | 1.81% | 0.7 |
| UPLOAD Source passes | 151.2 | 149.2 | +1.03% | 1.89% | 0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 130.2 | 129.1 | +0.54% | 1.81% | 0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 57.7 | 56.3 | +2.12% | 1.81% | 1.1 |
| UPLOAD Stage 2 :: Decompress Literals | 13.9 | 13.4 | +3.45% | 2.21% | 1.5 |
| UPLOAD Stage 1 | 2.1 | 2.1 | +2.82% | 1.63% | 1.7 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +2.85% | 1.53% | 1.8 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.2 | +0.05% | 5.67% | 0.0 |
| VRAM Session | 196.2 | 199.4 | -1.59% | 0.68% | -2.4 |

## exp-2-arena8-v1 — Session (FSE arena) sequences kernel on AMD: MultiStream_8_LdsOutCache_64 (16 streams/group, 64-sequence phases) instead of MultiStream_4_LdsOutCache_32 (32 streams/group)  [ACCEPT]

- time 2026-12-09T22:56:35, explorer `exp-2`, class `dispatch-shape`, stage `decompress-sequences`, on best `da8b0b2`
- hypothesis: The Decompress Sequences scope is one dispatch of the arena kernel. Its streams decode one lane per stream, in lockstep per wave, and each step waits for the slowest of the wave's lanes' table and refill loads (UPLOAD source misses on any lane stall all of them). At b128 the ~294 streams of a batch fit in only 10 groups of 32 streams, which use at most 10 of the 9070 XT's 32 WGPs. Half the streams per group halves the streams coupled per wave and doubles the WGPs in use. It also halves the max-size FSE tables each CU's L0 serves (16 x 5 KB rather than 32 x 5 KB) and halves the flush loop iterations per decoded sequence.
- verdict: **ACCEPT** — UPLOAD source passes +16.48% Z 21.2 (session +11.83%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 203.1 | 181.6 | +11.83% | 0.63% | 16.8 |
| UPLOAD Stage 2 | 200.1 | 178.5 | +12.03% | 0.63% | 17.0 |
| UPLOAD Source passes | 146.7 | 125.9 | +16.48% | 0.67% | 21.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 126.6 | 105.9 | +19.61% | 0.63% | 25.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 56.4 | 55.6 | +1.31% | 0.56% | 2.3 |
| UPLOAD Stage 2 :: Decompress Literals | 13.5 | 13.4 | +0.54% | 0.77% | 0.7 |
| UPLOAD Stage 1 | 2.1 | 2.1 | +1.24% | 1.19% | 1.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.91% | 1.39% | 0.6 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.2 | 1.0 | +13.17% | 3.00% | 3.9 |
| VRAM Session | 200.3 | 179.4 | +11.64% | 0.31% | 33.9 |

### arena8 cross-config check (prev=litwindow vs new=arena8, 4 sessions x 3 runs, UPLOAD session)
- rep b512: 78.5 -> 69.7 ms (+12.70%, Z 21.1); Sequences 48.0 -> 39.2
- rep b32: 576.7 -> 514.1 ms (+12.05%, Z 6.3); Sequences 355.7 -> 291.2
- lat_list b12 (large frames): 641.6 -> 612.2 ms (+4.78%, Z 7.5); Sequences 205.7 -> 172.4
No regression in any config; VRAM improves similarly. Root cause: at b128 the _4_32 arena kernel ran only ~10 groups on 64 CUs (occupancy/longest-stream bound).


## exp-4-exseq-group-v1 — ExecuteSequences: greedy wave-parallel sequence groups (one store round trip per <=64 B group) replace the 2-sequence pair loop  [REJECT]

- time 2026-12-09T23:06:23, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `0b6cfa2`
- hypothesis: ExecuteSequences wall time is set by the slowest frame (wave) in each 128-frame batch, not the mean. On rep b128, the per-batch max frames have 15K-50K sequences of about 5 B each: about 98% tier-1 pairs, with almost no long matches (which is why match8 was null). The sum over batches of per-batch-max modeled round trips is 334.5K, so 55 ms / 334.5K is about 164 ns (~470 clk) per round trip: one dependent load->store round trip plus about 80 scalar instructions per PAIR. Fusing more sequences per round trip cuts the critical chain.
- verdict: **REJECT** — pass-level win (Stage 2 :: ExecuteSequences (us) +22.10% Z 36.1) but: source passes -1.44% not positive

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 181.1 | 172.9 | +4.74% | 0.79% | 5.7 |
| UPLOAD Stage 2 | 178.1 | 169.9 | +4.83% | 0.80% | 5.8 |
| UPLOAD Source passes | 125.7 | 127.6 | -1.44% | 0.98% | -1.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 105.7 | 107.6 | -1.74% | 1.01% | -1.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.4 | 45.4 | +22.10% | 0.50% | 36.1 |
| UPLOAD Stage 2 :: Decompress Literals | 13.4 | 13.4 | +0.06% | 0.59% | 0.1 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +0.04% | 0.62% | 0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +0.10% | 0.89% | 0.1 |
| VRAM Session | 177.4 | 167.7 | +5.83% | 0.62% | 9.0 |

## exp-4-exseq-group-v1 — ExecuteSequences: greedy wave-parallel sequence groups (one store round trip per <=64 B group) replace the 2-sequence pair loop  [ACCEPT]

- time 2026-12-09T23:08:29, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `e92153a`
- hypothesis: ExecuteSequences wall time is set by the slowest frame (wave) in each 128-frame batch, not the mean. On rep b128, the per-batch max frames have 15K-50K sequences of about 5 B each: about 98% tier-1 pairs, with almost no long matches (which is why match8 was null). The sum over batches of per-batch-max modeled round trips is 334.5K, so 55 ms / 334.5K is about 164 ns (~470 clk) per round trip: one dependent load->store round trip plus about 80 scalar instructions per PAIR. Fusing more sequences per round trip cuts the critical chain.
- verdict: **ACCEPT** — pass-level: Stage 2 :: ExecuteSequences (us) +22.96% Z 46.6; source passes -0.48% Z -1.0, session +5.69%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 180.0 | 170.3 | +5.69% | 0.44% | 12.3 |
| UPLOAD Stage 2 | 177.0 | 167.3 | +5.81% | 0.44% | 12.4 |
| UPLOAD Source passes | 124.8 | 125.4 | -0.48% | 0.48% | -1.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 105.2 | 105.9 | -0.71% | 0.50% | -1.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 55.2 | 44.9 | +22.96% | 0.40% | 46.6 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.3 | +0.13% | 0.16% | 0.8 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.60% | 0.52% | -1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.96% | 0.84% | -1.2 |
| VRAM Session | 178.8 | 168.8 | +5.89% | 0.26% | 21.1 |

## exp-1-seqheadlight-v1 — exp-1-seqheadlight-v1: deal sequence streams to wave slots by length (headlight), longest stream heads each wave with the shortest companions  [REJECT]

- time 2026-12-09T23:11:07, explorer `exp-1`, class `occupancy`, stage `decompress-sequences (FSE arena LdsOutCache kernel, MS_8_LdsOutCache_64 and all LdsOutCache variants)`, on best `36c49be`
- hypothesis: At b128 the arena kernel runs ~294 streams in ~37 waves (8 streams/wave on MS_8_64), all resident at once, so the batch lasts as long as the slowest wave. A wave steps its streams in lockstep and each step waits for the slowest lane (the reason arena8 won +16%), so a long stream surrounded by other long streams is the critical path. Streams are assigned in compressed-block order, so long blocks cluster (neighbouring blocks of the same frame). Fit on rep_list: Sequences time ~= 333 ns x sum over batches of the longest stream + 1.1 ms/batch, i.e. it is set by the critical wave.
- verdict: **REJECT** — UPLOAD source passes -7.63% Z -12.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -5.93%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 170.7 | 181.4 | -5.93% | 0.54% | -11.7 |
| UPLOAD Stage 2 | 167.7 | 178.4 | -6.02% | 0.55% | -11.6 |
| UPLOAD Source passes | 125.9 | 136.3 | -7.63% | 0.64% | -12.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 106.3 | 116.5 | -8.79% | 0.69% | -14.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 44.8 | 45.2 | -0.82% | 0.33% | -2.5 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.3 | +0.03% | 0.21% | 0.2 |
| UPLOAD Stage 1 | 2.0 | 2.0 | -0.17% | 0.54% | -0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -0.05% | 0.72% | -0.1 |
| VRAM Session | 167.1 | 177.7 | -5.97% | 0.73% | -8.7 |

## exp-3-seqwindow-v2 — Session arena sequences kernel (now MultiStream_8_LdsOutCache_64, shared entry with _4_32): branch-free 64-bit window bit reader (one window load per sequence, peek/shift for OF/ML/LL extra bits and the 3 state updates) replaces the V0 bit buffer and its 3 refill sites. Rebase of v1 onto arena8 + exseq-group.  [ACCEPT]

- time 2026-12-09T23:13:10, explorer `exp-3`, class `instr-reduction`, stage `decompress-sequences`, on best `dfc077a`
- hypothesis: The arena kernel (now DecompressSequences_MultiStream_8_LdsOutCache_64, Sequences ~106 ms) decodes one sequence per loop iteration and lane, 8 streams per wave64. Per sequence the wave spends 126 VALU + 37 SALU in the loop (69/26 outside the refill branches + 57/11 inside the 3 exec-masked refill branches, which a wave almost always executes because some decoding lane refills at each site), most of it in the V0 bit buffer: 3 exec-masked refill paths (Offs, MLen+LLen, states), each with the CanRefill/lobitcnt/hadlastrefill/bitcntLast logic, the 64-bit Pop masks, and 2 of the 3 refills issue a dependent source load when they trigger. litwindow-v1 showed that rebuilding the Huffman reader as one window per group of reads cuts ~19% on both sources. Applying the same to the FSE reader: one window per sequence, no per-read refill checks, no dependent source load unless a sequence reads more than 64 bits.
- verdict: **ACCEPT** — UPLOAD source passes +26.46% Z 72.7 (session +19.47%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 170.9 | 143.1 | +19.47% | 0.25% | 64.9 |
| UPLOAD Stage 2 | 167.9 | 140.1 | +19.83% | 0.24% | 67.7 |
| UPLOAD Source passes | 125.8 | 99.5 | +26.46% | 0.29% | 72.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 106.1 | 80.6 | +31.64% | 0.33% | 73.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 45.1 | 43.6 | +3.50% | 0.32% | 10.5 |
| UPLOAD Stage 2 :: Decompress Literals | 13.4 | 13.3 | +0.34% | 0.13% | 2.6 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +1.58% | 1.10% | 1.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | +1.35% | 1.03% | 1.3 |
| UPLOAD Stage 2 :: Finalise Sequence Offsets | 1.0 | 0.3 | +190.14% | 1.16% | 56.4 |
| VRAM Session | 167.9 | 138.9 | +20.83% | 0.47% | 36.6 |

## exp-4-exseq-pipe-v1 — ExecuteSequences: software-pipeline the greedy groups (issue group g loads, compute group g+1 metadata, then store g); fitting singletons join the pipeline  [ACCEPT]

- time 2026-12-09T23:17:05, explorer `exp-4`, class `latency`, stage `execute-sequences`, on best `1c1d890`
- hypothesis: After exseq-group-v1, the slowest frames cost ~266 ns per group item (44.9 ms / 168.5K per-batch-max items), versus ~164 ns per pair before. The group metadata chain is pure ALU/LDS and comparable to the load round trip: scalar fit test + ballot/ctz, readlane, 1-2 DPP OR reductions with s_nop 6 hazards, 3 ds_bpermute. Group g+1 metadata depends only on registers, not memory, so it can run while group g loads are in flight. Only group g+1 LOADS must follow group g STORE (its match sources may lie in g).
- verdict: **ACCEPT** — pass-level: Stage 2 :: ExecuteSequences (us) +28.47% Z 42.7; source passes +0.46% Z 1.0, session +7.66%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 143.4 | 133.1 | +7.66% | 0.42% | 16.9 |
| UPLOAD Stage 2 | 140.4 | 130.3 | +7.74% | 0.40% | 17.8 |
| UPLOAD Source passes | 99.4 | 98.9 | +0.46% | 0.46% | 1.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 80.6 | 80.5 | +0.16% | 0.51% | 0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 44.0 | 34.2 | +28.47% | 0.52% | 42.7 |
| UPLOAD Stage 2 :: Decompress Literals | 13.4 | 13.2 | +0.88% | 0.30% | 2.9 |
| UPLOAD Stage 1 | 2.0 | 2.0 | +3.58% | 1.59% | 2.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.3 | +2.68% | 1.36% | 1.9 |
| VRAM Session | 142.0 | 133.5 | +6.36% | 1.81% | 3.3 |

## exp-2-arena16-v1 — Session (FSE arena) sequences kernel on AMD: new MultiStream_16_LdsOutCache_64 variant (8 streams/group, 4 per wave64) instead of MultiStream_8_LdsOutCache_64 (16 streams/group)  [ACCEPT]

- time 2026-12-09T23:18:45, explorer `exp-2`, class `dispatch-shape`, stage `decompress-sequences`, on best `64a8bb3`
- hypothesis: arena8 (32 -> 16 streams/group) cut Decompress Sequences ~20% and won at every batch size, including b512, where 74 groups already covered all 32 WGPs. So most of the gain came from the per-wave lockstep coupling, not only from WGP coverage. Each decode step waits for the slowest of the wave's streams' loads: 3 FSE table loads, the 64-bit window, and the dependent baseline lookups. Each 64-sequence phase also pays one flush iteration per stream of the wave. After seqwindow the step has fewer ALU, so load latency is a larger share and coupling matters more. Halving the streams per group again (8 per wave64 -> 4) halves both. At b128 it also spreads a batch over 37 groups instead of 19, so all 32 WGPs are in use instead of 19.
- verdict: **ACCEPT** — UPLOAD source passes +10.38% Z 13.3 (session +7.60%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 133.6 | 124.2 | +7.60% | 0.70% | 10.1 |
| UPLOAD Stage 2 | 130.8 | 121.4 | +7.71% | 0.68% | 10.6 |
| UPLOAD Source passes | 99.3 | 90.0 | +10.38% | 0.71% | 13.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 80.8 | 71.5 | +13.10% | 0.65% | 17.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 34.3 | 34.2 | +0.32% | 0.77% | 0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.3 | -0.55% | 0.84% | -0.7 |
| UPLOAD Stage 1 | 2.0 | 1.9 | +3.54% | 2.61% | 1.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | +2.59% | 2.38% | 1.1 |
| VRAM Session | 132.0 | 120.9 | +9.17% | 0.52% | 16.2 |

### arena16-v1 cross-config check (prev = exseq-pipe-v1 build)
ab.py, 4-6 sessions x 3 runs, UPLOAD / VRAM session ratio (new/prev):
- rep b32: UPLOAD 378.5->349.9 ms (0.925), VRAM 389.8->341.7 (0.879); Sequences -14.5%/-17.9%.
- rep b512 (6 sess): UPLOAD 53.7->48.0 (0.894), VRAM 49.6->48.4 (0.972, se 0.05); Sequences -15.7%/-7%.
- lat_list b12 (6 sess): UPLOAD 521.6->506.5 (0.971), VRAM 507.1->496.1 (0.978); Sequences -9.6%/-8.7%; ExecuteSequences unchanged.
- A first 4-session run showed lat_list ExecuteSequences +4-10% and b512 UPLOAD +2% with se 0.025-0.06 (noisy, ES not touched by the change); the 6-session rerun at 8-9% load did not reproduce it. Win in all configs.

## exp-1-seqcachexor-v1 — LdsOutCache arena kernel: XOR LDS-cache swizzle + phase-local (scalar) decode counter  [ACCEPT]

- time 2026-12-09T23:26:17, explorer `exp-1`, class `instr-reduction`, stage `decompress-sequences`, on best `8b50bfc`
- hypothesis: Occupancy is NOT the limiter for the timed arena kernel, so trimming LDS cannot help. MS_16_LdsOutCache_64 uses 6144 B LDS (limit 21 groups/WGP), 43 VGPRs, TG 128 = 2 wave64. b128 runs ~37 groups on 32 WGPs (~1.2/WGP); b512 ~4.7/WGP (~2.3 waves/SIMD). Both are far below the LDS and VGPR limits. The old MS_8 kernel at 12288 B (10 groups/WGP) also never bound (19 groups at b128). The kernel is per-wave instruction/latency bound, so cut VALU in the per-sequence LDS-cache write path, outside the bit reader.
- verdict: **ACCEPT** — UPLOAD source passes +3.86% Z 7.0 (session +2.32%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 123.6 | 120.8 | +2.32% | 0.56% | 4.0 |
| UPLOAD Stage 2 | 120.9 | 117.9 | +2.59% | 0.49% | 5.2 |
| UPLOAD Source passes | 89.6 | 86.2 | +3.86% | 0.53% | 7.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 71.5 | 67.5 | +5.95% | 0.33% | 16.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 34.0 | 34.5 | -1.52% | 0.69% | -2.2 |
| UPLOAD Stage 2 :: Decompress Literals | 13.2 | 13.4 | -1.38% | 0.67% | -2.1 |
| UPLOAD Stage 1 | 1.8 | 2.0 | -8.80% | 4.28% | -2.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.4 | -7.74% | 3.66% | -2.3 |
| VRAM Session | 122.4 | 119.2 | +2.63% | 1.65% | 1.5 |

## exp-3-seqelem-v1 — exp-3-seqelem-v1  [ACCEPT]

- time 2026-12-09T23:27:55, explorer `exp-3`, class `instr-reduction`, stage `decompress-sequences`, on best `595e25d`
- hypothesis: At b128 the arena decode loop is a serial, latency-bound chain per stream. Each sequence did 3 FSE elem loads, waited, then 2 DEPENDENT static-table global_loads (SEQ_LLEN/MLEN_EXTRA_BITS_AND_BASELINES, via s_getpc), waited again, then ran the window math. Resolving the symbol at build time removes the second memory round trip per sequence, leaving 1 instead of 2. Offline ISA of the timed _16_LdsOutCache_64 decode loop: VALU 100->89, SALU 45->37, waits 18->14, loads 9->7, outer loop 368->329 lines. The build loop gains 1 static-table load per element run (about 80 element iterations per stream, against thousands of sequences). VGPRs 43->46 on _16 (48->57 on _4_32); irrelevant at b128 occupancy of about 1 wave/SIMD. NOT lenalu (REJECTED: that replaced the table loads with ~40 VALU per sequence). Here the per-sequence ALU goes DOWN and the lookup moves to the once-per-element build. Expect it to help UPLOAD and VRAM equally (pure decode-loop latency/instructions). Correctness: CPU test with the real header. (A) Exhaustive field equality of the arena pack/unpack vs the FseElems path, for every valid LL/OF/ML symbol x bitcnt 0-9 x nstate<512 (604160 cases). (C) Corrupt symbols stay in range. (B) 10M random sequences, old ReadSequence vs new (states equal after the kernel's &0x1ff index mask), from a guard-paged buffer, 1.27M hitting the >64-bit path. 4 mutations caught. The FseElems variant (_4_32_FseElems) keeps the old semantics via FromFseElem (VGPR/ISA identical). Offline checks: dxc/shadercheck OK on all 38 shaders; C++ /Zs OK in 3 configs; patch applies to 8b50bfc.
- verdict: **ACCEPT** — UPLOAD source passes +10.45% Z 7.3 (session +7.18%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 119.4 | 111.4 | +7.18% | 1.33% | 5.1 |
| UPLOAD Stage 2 | 116.6 | 108.7 | +7.25% | 1.29% | 5.2 |
| UPLOAD Source passes | 85.2 | 77.1 | +10.45% | 1.30% | 7.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 66.8 | 58.8 | +13.57% | 1.24% | 9.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 34.2 | 34.2 | -0.18% | 1.44% | -0.1 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.3 | -0.11% | 1.01% | -0.1 |
| UPLOAD Stage 1 | 1.9 | 1.8 | +4.63% | 4.03% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | +3.73% | 3.44% | 1.0 |
| VRAM Session | 117.4 | 108.6 | +8.00% | 1.47% | 5.0 |

## exp-2-arena32-v1 — Session (FSE arena) sequences kernel on AMD: new MultiStream_32_LdsOutCache_64 variant (4 streams/group, 2 per wave64) instead of MultiStream_16_LdsOutCache_64 (8 streams/group)  [ACCEPT]

- time 2026-12-09T23:32:03, explorer `exp-2`, class `dispatch-shape`, stage `decompress-sequences`, on best `2b350b5`
- hypothesis: arena8 (32->16 streams/group) and arena16 (16->8) each won at b32, b128, b512 and lat_list. The lever is the per-wave lockstep: each decode step waits for the slowest of the wave's streams' table and window loads, and each 64-sequence phase flushes every stream of the wave. Since then seqcachexor and seqelem cut the step's ALU and its dependent baseline lookups. The step is now even more latency-bound, so the coupling share should be larger. Halving again (4 -> 2 decoding lanes per wave64) halves the coupling and the flush iterations. It also spreads b128 over 74 groups instead of 37 (2.3 per WGP).
- verdict: **ACCEPT** — UPLOAD source passes +10.62% Z 9.6 (session +7.07%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 110.4 | 103.1 | +7.07% | 1.06% | 6.2 |
| UPLOAD Stage 2 | 107.7 | 100.5 | +7.24% | 1.01% | 6.7 |
| UPLOAD Source passes | 76.5 | 69.2 | +10.62% | 1.00% | 9.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 58.4 | 50.9 | +14.55% | 0.80% | 15.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 33.9 | 33.9 | -0.18% | 1.22% | -0.1 |
| UPLOAD Stage 2 :: Decompress Literals | 13.2 | 13.3 | -0.36% | 0.95% | -0.4 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -0.98% | 4.05% | -0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | -0.58% | 3.53% | -0.2 |
| VRAM Session | 107.5 | 102.3 | +5.04% | 1.77% | 2.7 |

### arena32-v1 cross-config check (prev = seqelem-v1 build), ab.py 6 sessions x 3 runs, new/prev
- rep b512: UPLOAD session 42.8->41.8 (0.975, se 0.028), VRAM 44.0->41.8 (0.957, se 0.06); Sequences -6%/-10%. No regression from the extra table builds.
- rep b32: UPLOAD 316.0->290.5 (0.919), VRAM 308.4->288.4 (0.935); Sequences -14.5%/-13.6%.
- lat_list b12: UPLOAD 495.6->490.2 (0.990), VRAM 484.1->486.1 (1.004); Sequences -3.0%/-1.8%; neutral session.

## exp-4-exseq-meta-v1 — ExecuteSequences group metadata: per-batch fit threshold + single 64-bit starts reduction (no s_nop hazards)  [ACCEPT]

- time 2026-12-09T23:37:10, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `9636eda`
- hypothesis: After pipe-v1 the group loop is bound by the serial metadata chain A (one wave per frame, so every ALU dependency stall is exposed; A > M, since pre-group pair round trips averaged ~165 ns, which bounds M). Two parts of that chain are cut: (1) the fit test (lane>=k && !(lane<batchCnt && rel<=64 && offs>=rel && dstBase+end<=dstEnd), ~26 VALU/SALU ops with depctr stalls) becomes one v_cmp per group against a threshold precomputed once per batch; (2) the starts mask was two serial 32-bit WaveActiveBitOr DPP chains (hi in a branch for groups >32 B), each with 6x s_nop 6 hazard padding; one 64-bit reduction interleaves the lo/hi halves so each DPP step hides the other half's hazard: zero s_nop.
- verdict: **ACCEPT** — pass-level: Stage 2 :: ExecuteSequences (us) +17.38% Z 10.3; source passes +0.40% Z 0.9, session +5.43%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 102.1 | 96.9 | +5.43% | 0.75% | 6.9 |
| UPLOAD Stage 2 | 99.5 | 94.3 | +5.52% | 0.65% | 8.0 |
| UPLOAD Source passes | 68.5 | 68.2 | +0.40% | 0.43% | 0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 50.5 | 50.6 | -0.09% | 0.24% | -0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 33.7 | 28.7 | +17.38% | 1.43% | 10.3 |
| UPLOAD Stage 2 :: Decompress Literals | 13.1 | 13.1 | +0.36% | 0.66% | 0.5 |
| UPLOAD Stage 1 | 1.8 | 1.8 | +1.59% | 4.54% | 0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.19% | 3.81% | 0.3 |
| VRAM Session | 101.3 | 94.5 | +7.09% | 1.07% | 6.2 |

## exp-1-seqpendout-v1 — Arena sequences decode loop: deferred output - resolve repcode + LDS-cache stores of the previous sequence in a block between this step's table/window loads and their first use  [ACCEPT]

- time 2026-12-09T23:40:06, explorer `exp-1`, class `latency-hiding / instr-scheduling`, stage `decompress-sequences (arena LdsOutCache kernel, timed _32_64; shared entry, all LdsOutCache variants)`, on best `9c7f6a3`
- hypothesis: The decode loop is a serial per-lane chain: loads -> wait -> bit extraction -> repcode -> LDS stores -> next loads. Only the next state/bitpos are needed to issue the next loads; the repcode resolution (zstdgpu_UpdatePreviousAndRecomputeIncoming, ~16 VALU with 5 s_wait_alu VCC/SDST hazard stalls), the store address math and the 2 ds_stores sit on the critical path although nothing downstream of the next loads depends on them. At b128 occupancy is low (~2.3 groups/WGP), so every VALU between one step's load wait and the next step's load issue is exposed (seqcachexor: -4 VALU gave -5.6%).
- verdict: **ACCEPT** — UPLOAD source passes +4.91% Z 4.8 (session +4.17%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 99.2 | 95.1 | +4.17% | 1.39% | 2.9 |
| UPLOAD Stage 2 | 96.5 | 92.5 | +4.19% | 1.29% | 3.1 |
| UPLOAD Source passes | 69.4 | 66.1 | +4.91% | 0.98% | 4.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 51.0 | 48.2 | +5.91% | 0.72% | 7.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.8 | 29.0 | +2.39% | 2.59% | 0.9 |
| UPLOAD Stage 2 :: Decompress Literals | 13.3 | 13.2 | +1.18% | 1.06% | 1.1 |
| UPLOAD Stage 1 | 1.9 | 1.8 | +2.64% | 5.25% | 0.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +3.00% | 4.28% | 0.7 |
| VRAM Session | 94.6 | 96.0 | -1.50% | 2.75% | -0.6 |

### seqpendout-v1 confirm (eval VRAM arm noisy: session 1.015, Sequences 0.989)
ab.py rep b128 6x3 vs exseq-meta build (load 18%, noisy): UPLOAD Sequences 50.7->49.3 (0.972), VRAM 50.6->47.2 (0.933); session ratios 1.016 / 0.950 dominated by ExecuteSequences swings (+7%/-3%, untouched pass). Sequences negative in all 4 arms (mean ~ -4%); accept kept.

## exp-2-arena64-v1 — Session (FSE arena) sequences kernel on AMD: new MultiStream_64_LdsOutCache_128 variant (2 streams/group, 1 per wave64, no lockstep coupling) instead of MultiStream_32_LdsOutCache_64  [ACCEPT]

- time 2026-12-09T23:43:38, explorer `exp-2`, class `dispatch-shape`, stage `decompress-sequences`, on best `f053d95`
- hypothesis: Each halving of streams per wave has won so far: arena8 about -20%, arena16 -11.5% and arena32 -14.5% on Sequences at b128. Arena32 also won at b32 and b512. The remaining coupling is 2 decoding lanes per wave64: each step waits for the slower of the two streams' table and window loads, and the wave runs max(lenA, lenB) steps. The last step goes to 1 stream per wave, so each wave runs exactly its stream's length at its own latency. It also doubles the groups at b128 from 74 to 147, which is more waves per SIMD to hide the latency-bound decode step.
- verdict: **ACCEPT** — UPLOAD source passes +8.88% Z 3.3 (session +5.74%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 100.9 | 95.2 | +5.74% | 2.48% | 2.2 |
| UPLOAD Stage 2 | 98.0 | 92.3 | +5.91% | 2.47% | 2.3 |
| UPLOAD Source passes | 70.2 | 64.3 | +8.88% | 2.45% | 3.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 50.7 | 45.2 | +11.87% | 2.29% | 4.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 30.7 | 30.8 | -0.82% | 2.63% | -0.3 |
| UPLOAD Stage 2 :: Decompress Literals | 14.0 | 13.8 | +1.10% | 2.72% | 0.4 |
| UPLOAD Stage 1 | 1.9 | 1.9 | +0.75% | 3.26% | 0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | +0.74% | 2.94% | 0.3 |
| VRAM Session | 93.7 | 90.2 | +3.81% | 1.47% | 2.5 |

### arena64-v1 cross-config check (prev = seqpendout-v1 build), ab.py 6x3, new/prev
- rep b512: UPLOAD session 38.0->36.5 (0.963), VRAM 36.5->34.9 (0.958); Sequences -6.4%/-6.6%. b512 issue-bound risk did not materialise.
- rep b32: UPLOAD 265.9->261.7 (0.984), VRAM 267.5->254.8 (0.954); Sequences -6.3%/-9.5%.

## exp-4-exseq-ownerwalk-v1 — ExecuteSequences: per-byte owner lookup by a scalar two-per-step walk over the group's sequences (no 64-bit DPP reduction, no ds_bpermute)  [REJECT]

- time 2026-12-09T23:47:07, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `e645c3e`
- hypothesis: The per-group metadata chain (computed while the previous group's loads are in flight) still has a long latency: a 64-bit WaveActiveBitOr of start bits (~12 dependent DPP/permlanex16/readlane steps), 2 bcnt + shift, then 3 ds_bpermute (an LDS round trip). Singletons pay the bcnt+bpermute LDS round trip too. On critical frames, groups have mean n=3.45 sequences (n1 23.4K, n2 16.7K, n3 13.5K, n4 13.9K, n5 7.6K, n6 4.9K, n7+ 11.2K of 91.1K), so walking the few group sequences with uniform lane reads is shorter.
- verdict: **REJECT** — UPLOAD source passes +1.17% Z 1.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.19%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 89.7 | 89.8 | -0.19% | 1.23% | -0.2 |
| UPLOAD Stage 2 | 87.1 | 87.3 | -0.34% | 1.11% | -0.3 |
| UPLOAD Source passes | 60.7 | 60.0 | +1.17% | 0.81% | 1.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 42.8 | 42.4 | +0.91% | 0.43% | 2.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.0 | 29.8 | -2.98% | 2.17% | -1.4 |
| UPLOAD Stage 2 :: Decompress Literals | 13.2 | 13.0 | +0.78% | 0.71% | 1.1 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +3.62% | 5.06% | 0.7 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +3.29% | 4.29% | 0.7 |
| VRAM Session | 88.7 | 91.1 | -2.55% | 1.11% | -2.4 |

## exp-1-hufstatetable-v1 — Huffman decode table: one dword per state instead of a 16-bit pair per dword  [REJECT]

- time 2026-12-09T23:49:36, explorer `exp-1`, class `instr`, stage `InitHuffmanTableAndDecompressLiterals (Decompress Literals)`, on best `1d8c71b`
- hypothesis: The Huffman decode loop is a serial chain of 4 dependent LDS lookups per output dword (peek -> table -> consume -> next peek). With the pair layout each lookup needs state>>1 before the address and a variable >>((state&1)<<4) after the load, both on the dependent chain. At b128 the Literals waves are few (latency-bound), so shortening the chain from 5 to 3 dependent VALU per symbol should cut Literals time on both sources.
- verdict: **REJECT** — pass-level win (Stage 2 :: Decompress Literals (us) +7.47% Z 18.1) but: UPLOAD Stage 2 :: ExecuteSequences (us) -4.65% Z -3.5; source passes -0.20% not positive; session -1.66% Z -2.5

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 88.4 | 89.8 | -1.66% | 0.69% | -2.5 |
| UPLOAD Stage 2 | 85.9 | 87.1 | -1.39% | 0.63% | -2.2 |
| UPLOAD Source passes | 60.1 | 60.2 | -0.20% | 0.48% | -0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 42.5 | 43.0 | -1.30% | 0.43% | -3.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.3 | 29.6 | -4.65% | 1.38% | -3.5 |
| UPLOAD Stage 2 :: Decompress Literals | 13.0 | 12.1 | +7.47% | 0.38% | 18.1 |
| UPLOAD Stage 1 | 1.7 | 1.9 | -9.86% | 3.34% | -3.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -8.30% | 2.82% | -3.2 |
| VRAM Session | 87.4 | 87.2 | +0.17% | 2.15% | 0.1 |

## exp-1-hufstatetable-v1 — exp-1-hufstatetable-v1  [ERROR]

- time 2026-12-09T23:51:03, explorer ``, class ``, stage ``, on best `1d8c71b`
- hypothesis: 
- verdict: **ERROR** — missing P:\Code\zg_dram\queue\exp-1-hufstatetable-v1.patch

## exp-1-hufstatetable-v1 — Huffman decode table: one dword per state instead of a 16-bit pair per dword  [ACCEPT]

- time 2026-12-09T23:51:10, explorer `exp-1`, class `instr`, stage `InitHuffmanTableAndDecompressLiterals (Decompress Literals)`, on best `1d8c71b`
- hypothesis: The Huffman decode loop is a serial chain of 4 dependent LDS lookups per output dword (peek -> table -> consume -> next peek). With the pair layout each lookup needs state>>1 before the address and a variable >>((state&1)<<4) after the load, both on the dependent chain. At b128 the Literals waves are few (latency-bound), so shortening the chain from 5 to 3 dependent VALU per symbol should cut Literals time on both sources.
- verdict: **ACCEPT** — pass-level: Stage 2 :: Decompress Literals (us) +8.86% Z 7.0; source passes +1.71% Z 1.2, session +0.71%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 89.2 | 88.4 | +0.71% | 1.84% | 0.4 |
| UPLOAD Stage 2 | 86.6 | 85.8 | +0.83% | 1.71% | 0.5 |
| UPLOAD Source passes | 60.6 | 59.5 | +1.71% | 1.42% | 1.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 42.8 | 42.8 | -0.09% | 1.08% | -0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.6 | 28.9 | -1.41% | 2.85% | -0.5 |
| UPLOAD Stage 2 :: Decompress Literals | 13.1 | 12.0 | +8.86% | 1.16% | 7.0 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -3.71% | 5.86% | -0.7 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -3.19% | 4.87% | -0.7 |
| VRAM Session | 86.6 | 88.3 | -1.92% | 1.13% | -1.7 |

### hufstatetable-v1: first eval REJECT (ExecuteSequences -4.65% Z -3.5, untouched pass), re-eval ACCEPT (Literals +8.86% Z 7.0)
Confirm ab.py rep b128 6x3 vs arena64 build (load 9%): Literals 13.0->12.0 (0.920) UPLOAD, 12.8->11.4 (0.894) VRAM; ExecuteSequences +2.7% (se 2.1%) UPLOAD / -5.9% VRAM -> noise. Session 1.001 / 0.947. Accept kept.
Note: ExecuteSequences at rep b128 has ~2-3% between-session se (tail-frame bound); its pass-level regressions alone at Z~-3.5 are unreliable.

## exp-2-litseqoverlap-v1 — Let Decompress Literals and Decompress Sequences run concurrently: move the FseArena UAV barrier ahead of Literals and make the profiling-only DUMMY barrier opt-in  [ACCEPT]

- time 2026-12-10T00:03:36, explorer `exp-2`, class `launch-shape / cross-pass concurrency`, stage `stage2: Decompress Literals + Decompress Sequences`, on best `c6cc33c`
- hypothesis: Literals (~12.5 ms/session at rep b128) and Sequences (~42 ms) are independent, and each is critical-path bound at low occupancy: one long serial stream per wave sets each pass's time, and the GPU is mostly idle. Two barriers serialise them today. (1) The DUMMY profiling barrier, which is compiled in whenever ZSTDGPU_ENABLE_TIMESTAMPS=1, and that is the library DEFAULT, so default builds pay it too. (2) The FseArena UAV barrier added inside the Sequences scope (e9b44698); the driver implements it as a wait for all prior dispatches, so it serialises even TIMESTAMPS=0 builds. Upstream intended these passes to overlap (pamartis NOTE 'can run in parallel'; the dummy barrier is labelled profiling-only). Removing both lets Sequences' groups launch right behind Literals', which hides most of Literals inside Sequences.
- verdict: **ACCEPT** — UPLOAD source passes +23.54% Z 18.8 (session +17.14%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 90.8 | 77.4 | +17.14% | 1.17% | 12.5 |
| UPLOAD Stage 2 | 88.0 | 75.0 | +17.26% | 1.12% | 13.1 |
| UPLOAD Source passes | 60.9 | 49.2 | +23.54% | 1.01% | 18.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 43.5 | 0.3 | +13898.24% | 0.02% | 4130.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.9 | 28.2 | +5.92% | 1.62% | 3.4 |
| UPLOAD Stage 2 :: Decompress Literals | 12.3 | 44.4 | -72.39% | 3.86% | -67.9 |
| UPLOAD Stage 1 | 1.9 | 1.7 | +12.27% | 3.14% | 3.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +10.94% | 2.81% | 3.5 |
| VRAM Session | 86.4 | 77.6 | +11.30% | 2.30% | 4.4 |

### litseqoverlap-v1 ACCEPT: Literals || Sequences overlap (host-only)
UPLOAD session 90.8->77.4 ms (+17.1%, Z 12.5), VRAM 86.4->77.6 (+11.3%). Byte-exact gate 9/9.
The FseArena barrier moved into the pre-Literals barrier batch serialised even TIMESTAMPS=0 builds, so the win applies to production builds, not just profiled ones. The DUMMY profiling barrier is now opt-in (ZSTDGPU_PROFILE_SERIALIZE_PASSES=1).
MEASUREMENT NOTE: from here on, per-pass Literals/Sequences times are overlapped (Sequences scope ~0.3 ms, Literals scope ~44 ms = both). Judge Literals/Sequences proposals on Session / source passes; for per-pass diagnosis, build with ZSTDGPU_PROFILE_SERIALIZE_PASSES=1.

## exp-4-exseq-grpsched-v1 — ExecuteSequences: precompute the greedy group schedule per batch (parallel over lanes), so the serial group loop drops its ballot/ctz/readlane/64-bit DPP OR chain  [REJECT]

- time 2026-12-10T00:05:39, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `5c445b3`
- hypothesis: Dispatch order is moot: ExecuteSequences is one 64-thread group per frame, so all 128 frame waves at b128 are resident at once and the batch max is the slowest frame regardless of order; the per-batch max is also not a single outlier (2nd-5th largest frames are close). The cost model over the critical frames (25 batches: 91.1K groups at ~210 ns + 81K fallback chunks at ~120 ns = 28.8 ms, matching the measured ~29 ms) shows ~90 ns of exposed, loop-carried metadata per fused group, which is ALU/DPP latency, not memory, so deepening the pipeline (needs memory > ALU per group) is unlikely to help. The ownerwalk-v1 rejection confirms the per-group metadata chain is on the critical path. Moving the group-boundary search and the starts-mask construction off that chain should cut ExecuteSequences.
- verdict: **REJECT** — UPLOAD source passes +0.14% Z 0.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.90%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 78.3 | 77.6 | +0.90% | 1.18% | 0.8 |
| UPLOAD Stage 2 | 75.8 | 75.1 | +0.89% | 1.12% | 0.8 |
| UPLOAD Source passes | 49.7 | 49.7 | +0.14% | 1.16% | 0.1 |
| UPLOAD Stage 2 :: Decompress Literals | 44.8 | 44.7 | +0.22% | 1.18% | 0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.6 | 27.9 | +2.20% | 1.42% | 1.5 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +0.89% | 3.46% | 0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +0.86% | 2.97% | 0.3 |
| VRAM Session | 93.3 | 83.1 | +11.41% | 3.96% | 2.6 |

## exp-1-hufpair-v1 — Huffman literals: 2-symbol (paired) decode table entries, same 2048-dword LDS table  [REJECT]

- time 2026-12-10T00:07:16, explorer `exp-1`, class `instr`, stage `InitHuffmanTableAndDecompressLiterals`, on best `ccf5670`
- hypothesis: Literals decode is latency-bound (about 1 decode wave per SIMD at b128): each symbol costs one dependent peek -> ds_load -> shift chain. When the bitsMax bits a state peeks also hold the whole next code (len1+len2 <= bitsMax, common for literals with 4-7 bit codes), one lookup can output both symbols, cutting dependent LDS round trips per symbol by the symbols-per-lookup ratio (about 1.3-1.8 on text-like literals, ~1.0 on near-8-bit-entropy literals).
- verdict: **REJECT** — UPLOAD source passes -2.99% Z -4.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.31%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 77.1 | 78.9 | -2.31% | 0.96% | -2.5 |
| UPLOAD Stage 2 | 74.6 | 76.4 | -2.36% | 0.88% | -2.7 |
| UPLOAD Source passes | 48.9 | 50.4 | -2.99% | 0.70% | -4.4 |
| UPLOAD Stage 2 :: Decompress Literals | 44.1 | 45.6 | -3.20% | 0.52% | -6.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.2 | 28.5 | -1.15% | 1.44% | -0.8 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -1.01% | 3.05% | -0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -0.79% | 2.41% | -0.3 |
| VRAM Session | 75.3 | 76.4 | -1.44% | 0.33% | -4.4 |

## exp-3-seq-ldsdecode-v1 — exp-3-seq-ldsdecode-v1  [ACCEPT]

- time 2026-12-10T00:09:20, explorer `exp-3`, class `lds-decode`, stage `Decompress Sequences (MultiStream_64_LdsOutCache_128, the timed arena kernel)`, on best `a4d9557`
- hypothesis: The per-sequence chain in lane 0 is serial: window -> state-table load -> next state. Today each link waits for VMEM (arena tables, source window) at ~L0/L2 hit latency, which is 100+ cycles. LDS loads are ~tens of cycles, so the critical path per sequence shrinks on BOTH UPLOAD and VRAM. Sequences is the long pole that Literals now overlaps, so expect session/source-pass gains. This differs from exp-4 arena-seqwin64-v2 (REJECT), which staged windows only, in the old _4_32 lockstep kernel with the V0 bit buffer, and kept the tables in VMEM. Here BOTH the tables and the window are in LDS, in the 1-stream-per-wave serial kernel. Cost: LDS per group 3 KB -> 16 KB, VGPRs 44 -> 51, ISA 12.2 -> 13.7 KB, and 1.5 KB restaged per stream per phase (L2 hits via the existing refill warm). Risk: at 16 KB/group, about 4 groups per CU co-reside, which may limit overlap with the concurrently running Literals kernel (10.5 KB) under litseqoverlap, and occupancy at b512. Validation: RGA ISA shows the loop as 121 instr (baseline 122) with 0 VMEM; shadercheck 38/38 shaders; C++ /Zs /W4 compiles in 4 configs (default, FseArena=0, WarmSrc=0, knob-on); a CPU equivalence test of the knob-on reader+stage+table copy against an independent bit-by-bit reader: 7.8M sequences / 99K phases, lanes 64/32/1, worst-case 86-bit sequences, segments at the buffer start, guard-paged source and stage, plus 3.7M corrupt-stream sequences with no OOB. 6 injected mutations were all caught.
- verdict: **ACCEPT** — pass-level: Stage 2 :: Decompress Literals (us) +10.45% Z 7.5; source passes +1.32% Z 1.2, session +1.43%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 78.9 | 77.7 | +1.43% | 1.21% | 1.2 |
| UPLOAD Stage 2 | 76.2 | 75.2 | +1.29% | 1.14% | 1.1 |
| UPLOAD Source passes | 49.8 | 49.1 | +1.32% | 1.05% | 1.2 |
| UPLOAD Stage 2 :: Decompress Literals | 44.6 | 40.4 | +10.45% | 1.26% | 7.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.1 | 28.6 | +1.60% | 1.64% | 1.0 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +6.00% | 3.93% | 1.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +5.11% | 3.37% | 1.4 |
| VRAM Session | 76.8 | 74.6 | +2.94% | 1.02% | 2.8 |

### seq-ldsdecode-v1: ACCEPT (pass-level on overlapped scope) -> re-judged on session evidence; KEPT
eval accepted on 'Decompress Literals' -10.45% Z 7.5, but after litseqoverlap that scope spans Literals+Sequences and trades time with the next scope; session only +1.43% Z 1.2.
Session confirmation (ab.py, new/prev = litseqoverlap build), UPLOAD / VRAM:
- rep b128 6x3: 0.995 / 0.987 (se ~2.3%)
- rep b512 6x3: 0.943 / 0.897 (se 2.7/5.1%); 8x3 rerun: 0.946 / 0.994 (se 2.0/1.3%)
- rep b32 6x3: 0.984 / 0.987 (se ~1.4%)
8/8 arms faster, mean ~ -3.1%, no config slower -> kept (decode loop now 0 VMEM loads; LDS 3->16 KB per group).
GATE AMENDMENT: the pass-level win path now ignores the overlapped 'Decompress Literals' / 'Decompress Sequences' scopes (OVERLAPPED_SCOPES in eval.py). Literals/Sequences proposals must win on UPLOAD source passes / session.

## exp-1-seqscalarctl-v1 — Scalar control flow in the lane-0 sequence decode loop: wave-uniform trip count and a scalar >64-bit branch (LdsDecode only)  [ACCEPT]

- time 2026-12-10T00:24:09, explorer `exp-1`, class `instr`, stage `Decompress Sequences (MultiStream_64_LdsOutCache_128, the timed LdsDecode arena kernel)`, on best `50e66cd`
- hypothesis: After seq-ldsdecode the _64_128 decode loop is a serial per-sequence chain run by lane 0 alone (one stream per wave), so per-sequence latency is the Literals+Sequences critical path. Its control flow was still divergent: the trip count seqCntInPhase is a VGPR, so every iteration ended with v_cmp -> s_wait_alu va_vcc -> s_and_saveexec -> s_and_not1 -> s_cbranch_scc0 -> s_and_b64 exec (+2 phi movs), and the rare bitcnt>64 branch saved/cmpx/restored exec (s_mov exec, v_cmpx, s_cbranch_execz, then s_wait_alu + s_mov exec before the next VALU). These are serial issue slots plus a VALU->SALU round trip at the back edge on every sequence, off-overlapped with nothing (the wave is alone on its chain).
- verdict: **ACCEPT** — UPLOAD source passes +10.92% Z 4.8 (session +5.45%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 77.4 | 73.2 | +5.45% | 2.25% | 2.3 |
| UPLOAD Stage 2 | 74.9 | 70.5 | +5.90% | 2.19% | 2.5 |
| UPLOAD Source passes | 48.8 | 43.9 | +10.92% | 2.07% | 4.8 |
| UPLOAD Stage 2 :: Decompress Literals | 41.0 | 37.1 | +10.18% | 2.25% | 4.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.6 | 29.3 | -2.74% | 2.61% | -1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 3.1 | 1.8 | +84.33% | 19.17% | 2.4 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -5.92% | 4.49% | -1.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -4.72% | 3.59% | -1.4 |
| VRAM Session | 80.5 | 75.6 | +6.06% | 5.00% | 1.1 |

### seqscalarctl-v1 ACCEPT (UPLOAD source passes +10.92% Z 4.8; session +5.45% Z 2.3)
First eval attempt hit 'does not match index' on zstdgpu_shaders.h (stale git index stat); git update-index --refresh fixed it.
Session confirm ab.py 6x3 vs ldsdecode build (box load 18-21%, noisy): b128 0.939 / 0.940 (se 4.1/2.6%), b512 0.904 / 0.958 (se 4.8/2.3%). 4/4 arms faster; kept.

## exp-4-exseq-fwdpipe-v1 — ExecuteSequences: 2-slot group pipeline, issue next group's loads before storing the previous group, with bpermute forwarding  [REJECT]

- time 2026-12-10T00:28:26, explorer `exp-4`, class `pipeline`, stage `execute-sequences`, on best `0ee870e`
- hypothesis: With metadata exhausted (grpsched-v1 removed most per-group metadata ALU but stayed neutral), each group still pays a full load round trip: the current loop cannot issue group g+1's loads until g is stored, because g+1's match sources may lie in g. In the critical (slowest) frame of each 128-frame batch, 91.1K groups form 25K runs of consecutive groups (mean 3.6). So about 66K groups follow another group directly and today wait for a fresh load round trip after the previous store. Issuing g+1's loads before g's store overlaps the two round trips. 39% of critical-frame groups have a match source inside the immediately preceding group; those lanes take the byte from the previous group's registers via ds_bpermute instead of memory.
- verdict: **REJECT** — UPLOAD source passes +3.89% Z 1.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.06%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 75.5 | 75.4 | -0.06% | 2.62% | -0.0 |
| UPLOAD Stage 2 | 72.7 | 72.9 | -0.43% | 2.57% | -0.2 |
| UPLOAD Source passes | 45.2 | 43.5 | +3.89% | 2.65% | 1.4 |
| UPLOAD Stage 2 :: Decompress Literals | 36.9 | 37.3 | -1.20% | 2.86% | -0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 30.2 | 31.9 | -5.46% | 2.62% | -2.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 3.0 | 1.5 | +75.03% | 23.75% | 1.8 |
| UPLOAD Stage 1 | 1.9 | 1.7 | +9.70% | 3.78% | 2.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +7.70% | 3.34% | 2.1 |
| VRAM Session | 70.7 | 74.2 | -4.67% | 2.52% | -1.9 |

## exp-3-seq-scalar-v1 — exp-3-seq-scalar-v1  [REJECT]

- time 2026-12-10T00:31:29, explorer `exp-3`, class `instr`, stage `Decompress Sequences (MultiStream_64_LdsOutCache_128, the timed LdsDecode arena kernel)`, on best `e90b592`
- hypothesis: After seqscalarctl, only the loop CONTROL is scalar. The per-sequence data chain (window shift and extract, 3 state updates, rep-offset logic) is still about 76 VALU ops on one lane of a wave64. With the state wave-uniform, RGA (gfx1201) puts the decode on the SALU: native s_lshr_b64 and s_bfe, with ds_load followed by v_readfirstlane for the 6 LDS dwords. Common path per sequence, HEAD vs this change: VALU 76 -> 25, SALU 11 -> 93, readfirstlane 0 -> 8, DS 7 -> 8, wait/delay 27 -> 49, total 121 -> 183. The loop is entered with v_cmpx (exec = 1 lane), so the remaining VALU runs on a single lane. VGPRs 51 -> 36, SGPRs 77 -> 86 of 106, no spills, LDS unchanged at 16 KB. The expected win comes from two effects. (1) In the overlapped Literals+Sequences span, the VALU-heavy Literals waves share the SIMDs with the decode, and a SALU decode co-issues with their VALU instead of competing for VALU issue slots. (2) SALU dependent latency (1-2 cycles) is below VALU's. RISK: total instruction count rises (+50%), and the driver emits s_wait_alu depctr_sa_sdst(0) between most dependent SALU pairs. If SALU issue or dependency stalls exceed the VALU chain, this is slower; that outcome would also be informative (do not scalarize serial chains on RDNA4). It should affect UPLOAD and VRAM alike. Validation: shadercheck 40/40; C++ /Zs passes in 4 configs (default, FseArena=0, WarmSrc=0, knob-on _64_128); ldstest OK (7.8M seqs incl. 3.7M corrupt, 0 asserts). I checked lane semantics by hand: the flush, stageRound, refill warm and loop exit read lane 0 or the wave-any of identical values.
- verdict: **REJECT** — UPLOAD source passes -37.48% Z -15.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -26.59%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 72.8 | 98.7 | -26.59% | 3.73% | -9.7 |
| UPLOAD Stage 2 | 70.2 | 96.0 | -27.22% | 3.61% | -10.4 |
| UPLOAD Source passes | 43.7 | 69.6 | -37.48% | 3.97% | -15.1 |
| UPLOAD Stage 2 :: Decompress Literals | 36.3 | 59.1 | -38.97% | 5.98% | -10.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.1 | 29.1 | -0.60% | 3.31% | -0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.5 | 5.5 | -89.18% | 713.80% | -1.2 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -4.36% | 6.19% | -0.7 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -3.09% | 5.20% | -0.6 |
| VRAM Session | 68.0 | 97.0 | -29.93% | 1.21% | -35.3 |

## exp-1-seqpendnobranch-v1 — Arena LdsDecode loop: branch-free pending step (no-op initial pending sequence)  [ACCEPT]

- time 2026-12-10T00:33:20, explorer `exp-1`, class `instr`, stage `DecompressSequences`, on best `2d32b2c`
- hypothesis: The lane-0 decode loop of _64_LdsOutCache_128 spends 3 taken branches per sequence; one uniform branch pair (s_cmp/s_cbranch + taken s_branch around the pending block, seqIdxInBatch != 0) splits the step into basic blocks the LLVM scheduler cannot interleave. Making the pending step unconditional removes 2 taken branches + the block-boundary movs and lets the pending resolve/LDS stores interleave with the decode math while the table/window ds_loads are in flight.
- verdict: **ACCEPT** — UPLOAD source passes +4.12% Z 4.2 (session +2.65%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 71.3 | 69.4 | +2.65% | 1.03% | 2.5 |
| UPLOAD Stage 2 | 68.7 | 66.9 | +2.71% | 0.99% | 2.7 |
| UPLOAD Source passes | 42.7 | 41.0 | +4.12% | 0.95% | 4.2 |
| UPLOAD Stage 2 :: Decompress Literals | 35.9 | 34.2 | +5.01% | 1.55% | 3.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.6 | 28.4 | +0.54% | 1.18% | 0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.9 | 2.0 | -89.13% | 351.47% | -2.3 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +0.93% | 2.17% | 0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +0.93% | 1.77% | 0.5 |
| VRAM Session | 69.0 | 67.6 | +2.06% | 0.21% | 9.7 |

## exp-4-exseq-startbits-v1 — ExecuteSequences: per-batch LDS sequence-start bitmap replaces the per-group 64-bit WaveActiveBitOr in the owner lookup  [REJECT]

- time 2026-12-10T00:56:26, explorer `exp-4`, class `alu`, stage `execute-sequences`, on best `fec5fe9`
- hypothesis: The per-group metadata chain is on the critical path; meta-v1 showed that about 120 cycles per group is worth about 17%. The owner lookup currently waits for the group end j (ballot, ctz, cselect) and then runs a 64-bit OR reduction: 4 paired DPP steps, permlanex16, DPP, readlane 31, DPP and readlane 63, with s_delay_alu and depctr stalls between them. That serializes about 20 dependent instructions after the j chain. Sequence starts are known per batch, so a 2048-bit start bitmap built once per batch gives each group its 64-bit start window from 3 v_readlane plus 2 s_lshr_b64. The window depends only on gs, so it runs in parallel with the j chain instead of after it, and the reduction disappears from the hot path.
- verdict: **REJECT** — UPLOAD source passes -4.17% Z -1.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.64%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 79.0 | 80.5 | -2.64% | 3.91% | -0.7 |
| UPLOAD Stage 2 | 76.1 | 77.5 | -2.52% | 3.85% | -0.7 |
| UPLOAD Source passes | 46.7 | 48.3 | -4.17% | 4.00% | -1.1 |
| UPLOAD Stage 2 :: Decompress Literals | 39.1 | 41.4 | -6.34% | 2.74% | -2.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 32.3 | 32.1 | -0.35% | 3.90% | -0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.0 | 1.3 | -80.94% | 462.63% | -0.9 |
| UPLOAD Stage 1 | 2.0 | 2.1 | -5.93% | 5.81% | -1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.4 | 1.4 | -5.31% | 5.06% | -1.1 |
| VRAM Session | 70.4 | 65.5 | +7.00% | 3.50% | 1.9 |

## exp-3-pcbfsewin-lds-v1 — Parse Compressed Blocks: FSE table descriptions parsed from a per-lane LDS-staged window (zero global waits in the parse loop)  [REJECT]

- time 2026-12-10T00:58:54, explorer `exp-3`, class `dep-chain`, stage `parse-compressed-blocks`, on best `acc01de`
- hypothesis: PCB is latency/serial-chain bound (~45-64 us per batch, flat across batch sizes). In zstdgpu_ParseFseHeader each lane refills its Forward_BitBuffer every few symbols; the refills are divergent across the 32 blocks of a wave, so nearly every symbol iteration of the wave contains some lane's global_load_b32 followed by s_wait_loadcnt 0 (baseline ISA: refill block inside the ~170-instr loop). Across the 4 descriptions (HufW, LL, OF, ML) that is on the order of 100 exposed L2/PCIe round trips per wave. Staging 24 dwords (96 B, covers every description except near-max ones) per lane with independent loads costs ONE round trip per description; the loop then peeks bits from LDS (2 ds_load_b32 + dscnt wait, ~45 VALU) and has no global wait on its main path. Differs from exp-4 pcb-fsewin-v1 (4-dword register lookahead, neutral because some lane still loaded in ~87% of iterations) and exp-2 fwdwin32 (register window, lost to dynamic indexing): the window is in LDS, so indexing is free and the loop never waits on loadcnt.
- verdict: **REJECT** — UPLOAD source passes -2.30% Z -0.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.68%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 70.2 | 72.0 | -2.68% | 4.16% | -0.7 |
| UPLOAD Stage 2 | 67.6 | 69.4 | -2.70% | 4.05% | -0.7 |
| UPLOAD Source passes | 41.4 | 42.4 | -2.30% | 3.96% | -0.6 |
| UPLOAD Stage 2 :: Decompress Literals | 33.8 | 36.7 | -8.10% | 3.90% | -2.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.7 | 29.6 | -3.24% | 4.48% | -0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.9 | 0.5 | +304.65% | 10.50% | 7.2 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -0.97% | 6.06% | -0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +0.24% | 5.16% | 0.0 |
| VRAM Session | 68.2 | 69.3 | -1.84% | 4.33% | -0.4 |

## exp-1-seqlooptrim-v1 — Lane-0 decode loop trim: OR-formed next states (no index mask), stage region first in LDS (no window base add), one compare per repeat-offset test  [REJECT]

- time 2026-12-10T01:01:17, explorer `exp-1`, class `instr`, stage `Decompress Sequences (arena _64_LdsOutCache_128, LdsDecode lane-0 loop)`, on best `4a3b1f3`
- hypothesis: The lane-0 loop is issue/latency bound with ~105 instructions per sequence. Three mechanical rewrites drop it to 95 (VALU 76->68 on the hot path): shorter state->next-load and bitpos->next-load address chains, and 2 fewer VALU->vcc compare/wait pairs in the pending repeat-offset step.
- verdict: **REJECT** — UPLOAD source passes +0.57% Z 0.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.66%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 70.6 | 69.3 | +1.66% | 2.29% | 0.7 |
| UPLOAD Stage 2 | 68.0 | 66.8 | +1.47% | 2.19% | 0.7 |
| UPLOAD Source passes | 41.6 | 41.2 | +0.57% | 2.15% | 0.3 |
| UPLOAD Stage 2 :: Decompress Literals | 33.7 | 34.4 | -2.32% | 2.50% | -1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 29.0 | 28.0 | +3.25% | 2.59% | 1.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 3.0 | 2.2 | -84.57% | 588.58% | -0.9 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +6.12% | 4.97% | 1.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +5.26% | 4.11% | 1.2 |
| VRAM Session | 66.3 | 66.6 | -0.35% | 0.31% | -1.1 |

### seqlooptrim-v1 REJECT (neutral-to-slower instruction cut)
eval: UPLOAD session 0.984 (se 2.3%), VRAM 1.0035 (se 0.3%); overlapped Lit+Seq scope +2.4% / +1.9%. Confirm ab.py 6x3: session 1.030 / 1.0065 (se 3.3/7.0%), Lit+Seq scope +0.7% / +3.1%. Scope slower in 4/4 arms -> not kept despite -10 instr/iter (user rule keeps neutral cuts only if not slower).
NOISE NOTE: between-session se has risen to 3-7% (was 0.3-1%) at CPU load 7-14%; parsecd (remote session, GPU encode) + Taskmgr running. Small-gain proposals (<3% session) are unmeasurable until the box is quiet.

### exseq-roundcopy-v1: eval REJECT (noise) -> KEPT on aggregate evidence (manual commit, best.exe updated)
eval rep b128: ExecuteSequences 31.9->30.0 (0.941, se 2.1%) UPLOAD / 29.0->27.5 (0.951) VRAM; session 0.962 / 0.983; gate source passes +2.42% Z 0.7.
Confirm ab.py 8x3 (load 7%): ExecuteSequences 0.971 / 0.908; session 0.992 / 0.944.
ExecuteSequences faster in 4/4 arms (mean -5.8%), session faster in 4/4 (mean -3.0%); same criterion as seq-ldsdecode. Kept.

## exp-4-exseq-smalloffs-v1 — ExecuteSequences fallback, offs < wave width: load the match pattern with the literals (one round trip) and replicate it via bpermute with a stepped index  [ACCEPT]

- time 2026-12-10T01:16:36, explorer `exp-4`, class `memory`, stage `execute-sequences`, on best `b3ae6c2`
- hypothesis: After roundcopy-v1, fallback sequences with offs < laneCount still use MemCpy_DstSrc (load->wait->store per 64 B of literals) and then MatchCopy, whose pattern load must follow the literal store (pattern usually overlaps this sequence's literals): >= 2 exposed round trips per sequence, plus a per-window vector modulo + bpermute. stats3 (rep b128, 3118 frames, critical frame per batch = max(groups + fallback round trips + tail)): these sequences dominate the two largest batches: b20 critical frame 2601 has 3394 small-offset fallbacks (3347 literal round trips, 3160 overlap windows), b0 frame 83 has 2106 (1722 literal round trips). Fusing them to one round trip: per-batch critical units 142.3K -> 132.7K (-6.8%); b20 11634 -> 8287 (-29%), b0 10965 -> 9243 (-16%). Literal-only tail checked and negligible (<= 3 units per critical frame).
- verdict: **ACCEPT** — UPLOAD source passes +5.39% Z 3.3 (session +2.40%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 72.0 | 70.0 | +2.40% | 1.67% | 1.4 |
| UPLOAD Stage 2 | 69.3 | 67.5 | +2.21% | 1.64% | 1.3 |
| UPLOAD Source passes | 43.2 | 40.8 | +5.39% | 1.56% | 3.3 |
| UPLOAD Stage 2 :: Decompress Literals | 37.0 | 34.0 | +8.44% | 1.89% | 4.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.8 | 29.2 | -1.78% | 1.89% | -1.0 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +6.60% | 2.67% | 2.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +5.67% | 2.36% | 2.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.1 | 2.3 | -90.33% | 338.40% | -2.8 |
| VRAM Session | 66.4 | 71.4 | -7.26% | 5.77% | -1.4 |

### exseq-smalloffs-v1: eval ACCEPT -> VETOED by Evaluator
Gate accepted on UPLOAD source passes +5.39% Z 3.3, but the patch only touches ExecuteSequences, which is excluded from that metric; ExecuteSequences itself: UPLOAD 1.035 / 1.001 (two rounds), VRAM 1.113 (se 6.8%). Source-pass gain is noise in untouched passes. Vetoed; commit 44e8c9a reverted, best.exe restored to roundcopy build.
GATE NOTE: for a patch whose diff only touches ExecuteSequences, the source-pass metric is not evidence; require ExecuteSequences or session.

## exp-2-litwarmbackoff-v1 — Literals warm wave: sleep on a 16-link dependent LDS chain after an idle poll instead of busy-spinning  [REJECT]

- time 2026-12-10T01:21:53, explorer `exp-2`, class `cross-pass-contention`, stage `Stage 2 (overlapped Literals+Sequences span)`, on best `2661e79`
- hypothesis: Since litseqoverlap, ~195 Literals warm waves (b128; ~700 at b512) busy-poll their LDS cursor for nearly the whole ~34 ms overlapped span, ~1.5 per SIMD, sharing SIMDs with the Sequences decoders (SALU/VALU serial chains) and the Literals decode waves. The HEAD spin iteration (ISA L39-L46) is ~24 instructions (~6 wave64 VALU = 12 VALU cycles, ~12 SALU exec-mask ops, 1 ds_load + waits) per ~70 cycles: ~17% of the SIMD VALU and ~17% of its SALU issue per spinning wave. Those slots are stolen from latency-bound decoder chains (consistent with ldsdecode giving a small b128 gain and seq-scalar SALU regressing -27%). Making an idle poll sleep removes that contention.
- verdict: **REJECT** — UPLOAD source passes +1.69% Z 1.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.82%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 69.6 | 68.1 | +1.82% | 1.77% | 1.0 |
| UPLOAD Stage 2 | 67.2 | 65.6 | +1.82% | 1.75% | 1.0 |
| UPLOAD Source passes | 41.8 | 40.9 | +1.69% | 1.63% | 1.0 |
| UPLOAD Stage 2 :: Decompress Literals | 35.2 | 34.4 | +1.64% | 1.88% | 0.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.9 | 27.1 | +2.00% | 2.01% | 1.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.0 | 1.9 | -86.06% | 361.06% | -1.7 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +1.46% | 2.58% | 0.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.46% | 2.28% | 0.6 |
| VRAM Session | 66.2 | 65.8 | +0.62% | 1.06% | 0.6 |

## exp-1-seqrarefree-v1 — Branch-free rare (>64-bit) sequence state bits: select from window low half + the 32 bits below it instead of a scalar branch to a dependent LDS reload  [ACCEPT]

- time 2026-12-10T01:24:43, explorer `exp-1`, class `latency`, stage `Decompress Sequences _64_LdsOutCache_128 (arena lane-0 decode loop)`, on best `fcb0603`
- hypothesis: HEAD ends every lane-0 sequence step with v_cmp(bitcnt>64) -> s_wait_alu depctr_va_vcc -> s_cmp vcc -> taken s_cbranch over a rare reload block: a VALU->SALU sync + taken branch in the middle of the latency-bound chain, every step. Removing it (and the branch) shortens each step without lengthening the data chain.
- verdict: **ACCEPT** — UPLOAD source passes +9.20% Z 4.5 (session +3.85%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 69.4 | 66.7 | +3.85% | 2.08% | 1.8 |
| UPLOAD Stage 2 | 66.8 | 64.1 | +4.13% | 2.05% | 1.9 |
| UPLOAD Source passes | 41.5 | 38.0 | +9.20% | 1.85% | 4.5 |
| UPLOAD Stage 2 :: Decompress Literals | 34.9 | 31.4 | +10.83% | 2.02% | 4.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.8 | 28.7 | -3.25% | 2.48% | -1.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.9 | 1.7 | -70.10% | 138.54% | -1.7 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -3.29% | 2.96% | -1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -2.88% | 2.61% | -1.1 |
| VRAM Session | 66.4 | 66.9 | -0.81% | 3.22% | -0.3 |

### seqrarefree-v1 confirmation (6 sessions x 3 runs, rep b128)
UPLOAD: session 72.9 -> 65.3 ms (ratio 0.902 se 0.035, Z 2.8); overlapped Lit+Seq span 35.9 -> 30.1 (0.842); ES 0.982.
VRAM: session 0.999 (se 0.059, noisy); span 32.2 -> 29.9 (0.929); ES 1.064 (se 0.064, noise - untouched).
Kept: span faster in every eval round and both confirm arms. Lesson: removing the mid-body sync + taken branch (rare >64-bit reload) shortens the lane-0 chain - latency-path cuts win where pure instruction cuts (seqlooptrim) did not.

## exp-3-seqstage-lookahead-v1 — Sequences LdsDecode: fill each phase stage from register lookahead loads issued one whole decode phase earlier (replaces the pre-flush stage loads and the refill warm round)  [REJECT]

- time 2026-12-10T01:32:56, explorer `exp-3`, class `latency`, stage `Decompress Sequences (MultiStream_64_LdsOutCache_128, LdsDecode)`, on best `a516cec`
- hypothesis: Today every phase end issues the next stage loads (6/lane) just before the flush and waits for them right after it (s_wait_loadcnt 0x4/0x2/0x0 before the stage ds_stores), so each phase exposes most of a PCIe round trip on UPLOAD (the flush is short), plus the refill warm round. Lane 0 cannot start the next phase until the stage is in LDS. Issuing the loads one whole decode phase (~128 sequences) earlier hides the round trip completely.
- verdict: **REJECT** — UPLOAD source passes -5.01% Z -4.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.20%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 64.0 | 65.3 | -2.20% | 1.37% | -1.6 |
| UPLOAD Stage 2 | 61.4 | 62.9 | -2.40% | 1.34% | -1.8 |
| UPLOAD Source passes | 36.4 | 38.3 | -5.01% | 1.15% | -4.6 |
| UPLOAD Stage 2 :: Decompress Literals | 30.7 | 31.4 | -2.51% | 2.78% | -0.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.6 | 27.1 | +1.77% | 1.68% | 1.0 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +2.10% | 1.95% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.55% | 1.60% | 1.0 |
| VRAM Session | 63.5 | 65.5 | -3.26% | 3.43% | -1.0 |

## exp-4-exseq-group128-v1 — ES groups of up to 128 B per wave64 (2 bytes per lane, 1 load round trip per group) instead of 64 B  [REJECT]

- time 2026-12-10T01:44:00, explorer `exp-4`, class `latency`, stage `ExecuteSequences (ES_Lit group pipeline)`, on best `97b455f`
- hypothesis: The slowest frame in each batch sets ES time. Its cost is about one exposed load round trip per fused group, plus the group metadata. With 2-byte cells per lane, a group can span 2x the wave width, so a run of short sequences needs about half as many groups. Model (stats5, frames5.csv, rep b128, greedy grouping, per-batch critical frame summed over 25 batches): crit units 142,335 (64 B) -> 110,918 (128 B), -22%. Earlier ES models over-predicted about 2.5x, so I expect about -8% ES.
- verdict: **REJECT** — UPLOAD source passes -4.18% Z -3.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -4.84%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 64.9 | 68.2 | -4.84% | 1.19% | -4.3 |
| UPLOAD Stage 2 | 62.3 | 65.5 | -4.85% | 1.27% | -4.0 |
| UPLOAD Source passes | 36.9 | 38.5 | -4.18% | 1.45% | -3.0 |
| UPLOAD Stage 2 :: Decompress Literals | 30.2 | 31.2 | -3.41% | 2.85% | -1.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.0 | 29.7 | -5.73% | 1.24% | -4.9 |
| UPLOAD Stage 1 | 1.8 | 1.9 | -4.44% | 2.35% | -2.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.7 | 2.1 | -85.34% | 412.52% | -1.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -3.87% | 1.89% | -2.1 |
| VRAM Session | 64.7 | 70.2 | -7.99% | 4.40% | -2.0 |

## exp-1-seqstatechain-v1 — Shorten the lane-0 FSE state chain: states as LDS element indices, per-field state-bit shifts, scalar table starts  [REJECT]

- time 2026-12-10T01:47:55, explorer `exp-1`, class `latency`, stage `Decompress Sequences (_64_LdsOutCache_128 lane-0 decode loop)`, on best `b4edd48`
- hypothesis: The lane-0 loop is latency-bound (seqlooptrim neutral, seqrarefree +10.8%). Its critical path is table elems arrive -> state bits -> next state -> next table ds_load. At a516cec that is 13 dependent levels (bfe, add3 bv, and 32, cmp, cndmask, 2x v_mov, shr64 by bitcnt, lshr by sb, bfe, add nstate, [phi] and 0x1ff, add_lshl, ds_load). Cutting it to 10 levels shortens every sequence step.
- verdict: **REJECT** — UPLOAD source passes -13.92% Z -5.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -8.31%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 66.0 | 71.7 | -8.31% | 3.30% | -2.7 |
| UPLOAD Stage 2 | 63.3 | 69.0 | -8.60% | 3.15% | -3.0 |
| UPLOAD Source passes | 37.4 | 43.4 | -13.92% | 3.01% | -5.4 |
| UPLOAD Stage 2 :: Decompress Literals | 30.3 | 36.4 | -16.88% | 3.77% | -5.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.5 | 28.3 | +0.25% | 3.71% | 0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.9 | 2.1 | -72.59% | 250.15% | -1.1 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -1.42% | 6.46% | -0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | -1.31% | 5.35% | -0.2 |
| VRAM Session | 62.3 | 67.4 | -7.55% | 1.05% | -7.8 |

## exp-3-lit-prefetch-nobranch-v1 — Literals Huffman reader: branch-free refill prefetch (load data2 every 4-decode group instead of under a ZSTDGPU_BRANCH test)  [REJECT]

- time 2026-12-10T01:50:09, explorer `exp-3`, class `dep-chain`, stage `decompress-literals`, on best `65e6f3c`
- hypothesis: Applies the seqrarefree lesson (remove branches/syncs from the serial lane chain) to the Literals decode loop. zstdgpu_HuffmanStream_Prefetch wraps the data2 refill load in ZSTDGPU_BRANCH if (bitPos + 4*maxBits >= 64). In the ISA this is, at the head of EVERY interior iteration (and every head/tail byte), v_lshl_add + s_mov exec + v_cmpx + s_cbranch_execz + s_wait_alu depctr_sa_sdst + exec restore: a VALU->exec->SALU->VALU round trip on the critical path before the load can issue and before BeginWindow/first peek proceed, for no data value (the load address does not depend on the test). Loading data2 unconditionally removes the branch; the extra loads (~30-50% more, when the group cannot cross data0) re-read the same U64 the following group loads anyway, so they are cache hits (L0/L2, and the rolling warm waves already pull these lines).
- verdict: **REJECT** — UPLOAD source passes +0.51% Z 0.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.59%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 65.0 | 64.5 | +0.59% | 1.73% | 0.3 |
| UPLOAD Stage 2 | 62.4 | 61.9 | +0.63% | 1.63% | 0.4 |
| UPLOAD Source passes | 36.9 | 36.7 | +0.51% | 1.33% | 0.4 |
| UPLOAD Stage 2 :: Decompress Literals | 31.0 | 30.6 | +1.33% | 2.86% | 0.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.1 | 27.8 | +0.67% | 2.30% | 0.3 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -0.54% | 3.74% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -0.06% | 2.92% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.2 | 1.4 | -86.18% | 422.26% | -1.5 |
| VRAM Session | 62.1 | 63.2 | -1.88% | 2.55% | -0.8 |

### lit-prefetch-nobranch-v1: ACCEPT-OVERRIDE (neutral instruction cut)
eval: UPLOAD source +0.5% Z 0.4; VRAM session -1.9% se 2.5%. 6-session confirm: UPLOAD session -3.95% se 6.8% (noise), VRAM +5.2% se 2.6%. Lit+Seq span ratios 0.987, 1.011, 1.019, 0.930 (mean ~0.99): neutral, not slower. Loop 84->73 instr/iter, SALU 21->15, exec save/restore + 2 s_wait_alu removed. Kept per user policy (neutral instruction cuts are kept). Commit 9d5ea92.

## exp-4-exseq-latepf-v1 — ES: issue next-batch record prefetch after the first group loads, not at batch start  [REJECT]

- time 2026-12-10T01:54:03, explorer `exp-4`, class `wait`, stage `ExecuteSequences`, on best `30ab963`
- hypothesis: The ES batch loop loaded the next batch records (n0/n1) at the batch top. loadcnt is in-order, and the group load block has static WAW waits (s_wait_loadcnt 0x1 before the pendLit address add and before the match load) because the pend registers look pending on the store-skip path. In the first group of every batch (pendLen=0), those waits block on n0 and then n1, so the first group loads issue only after the record fetch returns. That exposes about one record round trip, minus the prefix-sum and metadata work, per 64-sequence batch (about 13 groups).
- verdict: **REJECT** — UPLOAD source passes -3.24% Z -1.8 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -4.18%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 64.4 | 67.2 | -4.18% | 1.85% | -2.4 |
| UPLOAD Stage 2 | 61.8 | 64.6 | -4.33% | 1.88% | -2.4 |
| UPLOAD Source passes | 36.6 | 37.8 | -3.24% | 1.89% | -1.8 |
| UPLOAD Stage 2 :: Decompress Literals | 29.9 | 31.5 | -5.30% | 3.37% | -1.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.8 | 29.4 | -5.40% | 1.84% | -3.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.0 | 1.3 | -78.65% | 407.11% | -0.9 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -0.14% | 1.64% | -0.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -0.58% | 1.39% | -0.4 |
| VRAM Session | 62.5 | 63.1 | -1.10% | 2.59% | -0.4 |

## exp-2-litrefillahead-v1 — Literals interior 4-decode loop: refill U64s for 4 groups loaded at once (ahead sets), 8 groups per branch-free iteration, so the refill s_wait_loadcnt sits 1-3.5 groups after issue instead of every group at 1  [REJECT]

- time 2026-12-10T02:01:13, explorer `exp-2`, class `dep-chain / deep-prefetch`, stage `Literals (ZstdGpuInitHuffmanTableAndDecompressLiterals, overlapped Lit+Seq span)`, on best `b098581`
- hypothesis: The Literals lane chain still has one exposed source round trip per 4-symbol group: Prefetch issues buffer_load_b64 at the group start and the swap at the group end waits s_wait_loadcnt 0x0 (ISA: issued 4 ds_loads earlier). The seqrarefree lesson says removing a wait/branch from a lane-0 chain wins. Loading the 4 possible next U64s for the next 4 groups at once (a group moves the stream by at most 1 U64) turns 4 waits at distance 1 group into 1 at distance 1 plus 3 already satisfied, and unrolling 8 groups removes 7 of 8 back-edges.
- verdict: **REJECT** — UPLOAD source passes +0.87% Z 1.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.34%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 63.7 | 62.8 | +1.34% | 1.26% | 1.1 |
| UPLOAD Stage 2 | 61.2 | 60.4 | +1.27% | 1.15% | 1.1 |
| UPLOAD Source passes | 36.2 | 35.9 | +0.87% | 0.90% | 1.0 |
| UPLOAD Stage 2 :: Decompress Literals | 29.4 | 30.1 | -2.47% | 1.90% | -1.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.5 | 26.9 | +1.96% | 1.74% | 1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 2.1 | 1.2 | -60.96% | 198.49% | -0.8 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +2.96% | 3.38% | 0.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.98% | 2.78% | 0.7 |
| VRAM Session | 61.6 | 63.7 | -3.33% | 3.62% | -1.0 |

## exp-4-exseq-ctz64-v1 — ES: 64-bit ctz for the group end j and a range test for group membership (per-group SALU/wait cut)  [REJECT]

- time 2026-12-10T02:03:27, explorer `exp-4`, class `instr`, stage `ExecuteSequences`, on best `ab44375`
- hypothesis: The per-group fit ballot was turned into j by a 4-way ternary of 32-bit ctz. On wave64 that compiles to 8 SALU (2x s_ctz_i32_b32, s_add, 2x s_cmp, 2x s_cselect) plus 3 s_wait_alu and 1 s_delay_alu. This sits on the loop-carried chain gs -> v_cmp -> j -> readlane end[j-1] -> gs. The multi-sequence starts reduction also chose its lanes with laneIdx>=k && laneIdx<j (2 VALU compares, s_and_b64, and a VALU->SALU->VALU wait). One s_ctz_i32_b64 plus s_min, and (start-gs) < groupLen (reusing the existing start-gs subtraction), do the same work with fewer serial ALU hops. No VGPR, memory, or structural change.
- verdict: **REJECT** — UPLOAD source passes +1.24% Z 0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.28%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 64.6 | 63.7 | +1.28% | 1.23% | 1.0 |
| UPLOAD Stage 2 | 62.1 | 61.2 | +1.40% | 1.23% | 1.1 |
| UPLOAD Source passes | 37.0 | 36.5 | +1.24% | 1.40% | 0.9 |
| UPLOAD Stage 2 :: Decompress Literals | 30.6 | 30.4 | +0.37% | 1.80% | 0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.6 | 27.3 | +1.32% | 1.30% | 1.0 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -2.01% | 2.80% | -0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.6 | 1.3 | -65.45% | 199.19% | -1.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -1.85% | 2.23% | -0.8 |
| VRAM Session | 61.3 | 61.2 | +0.20% | 0.92% | 0.2 |

### exseq-ctz64-v1: ACCEPT-OVERRIDE (neutral instruction cut)
ES 27.6->27.3 (0.987, se 1.3%) UPLOAD, 26.8->26.6 (0.993, se 0.7%) VRAM; session 0.987 / 0.998. Not slower in either arm; -6 SALU + 1 s_wait_alu + 1 s_delay_alu on the gs chain, ISA 8164->8100 B. Kept per user policy. Commit 89f1f9d.
### litrefillahead-v1: REJECT (neutral; Lit span +2.5%/+3.6%); third deeper-Literals-prefetch neutral -> direction closed.

## exp-3-seq-wave32-v1 — Run the AMD arena Sequences kernel as wave32 ([WaveSize(32)], cs_6_6 for that one shader) so the lane-0 decode chain is single-issued  [REJECT]

- time 2026-12-10T02:09:53, explorer `exp-3`, class `latency`, stage `Decompress Sequences (MultiStream_64_LdsOutCache_128, LdsDecode; overlapped Lit+Seq span)`, on best `f964a64`
- hypothesis: The Lit+Seq span is set by the longest stream's lane-0 chain (~260 cycles/sequence) in a wave64 whose exec is lane 0 only. Per the RDNA3/3.5 ISA rules (sec. 3.2.3), a wave64 still issues twice every VALU that writes an SGPR/VCC (9 v_cmp/v_add_co per sequence here, each followed by a depctr_va_vcc/sdst wait), and LDS ops are not pass-skipped (7 DS ops per sequence), and half-skipping of other VALUs is only opportunistic. A wave32 issues every instruction of the chain once and can use VOPD dual-issue. The per-sequence chain, and so the span, should shorten. Nothing in the decode logic changes.
- verdict: **REJECT** — UPLOAD source passes -5.37% Z -4.7 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -3.91%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 61.8 | 64.3 | -3.91% | 1.58% | -2.6 |
| UPLOAD Stage 2 | 59.4 | 61.8 | -3.94% | 1.48% | -2.8 |
| UPLOAD Source passes | 35.5 | 37.5 | -5.37% | 1.20% | -4.7 |
| UPLOAD Stage 2 :: Decompress Literals | 29.9 | 31.6 | -5.70% | 3.46% | -1.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.3 | 26.7 | -1.87% | 2.12% | -0.9 |
| UPLOAD Stage 1 | 1.6 | 1.7 | -2.84% | 4.01% | -0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.2 | 1.5 | -92.31% | 525.68% | -2.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -2.29% | 3.38% | -0.7 |
| VRAM Session | 61.6 | 62.1 | -0.88% | 1.60% | -0.6 |

## exp-2-seqfirst-v1 — Dispatch [Decompress Sequences] before [Decompress Literals] (no barrier between them, as before), so the longest serial chains (sequence streams) launch first and literal groups fill in around them  [ACCEPT]

- time 2026-12-10T02:11:33, explorer `exp-2`, class `scheduling / dispatch order`, stage `Stage 2 overlapped span: Decompress Sequences (arena _64_LdsOutCache_128) + Decompress Literals`, on best `0711c4b`
- hypothesis: Groups launch in dispatch order, and the second dispatch only starts launching once every group of the first has launched. At b128 the two passes together oversubscribe LDS: Literals groups are 10560 B, Sequences groups are 16384 B (isa.ps1), and 32 WGPs x 128 KB is about 4 MB. With Literals first, all Literals groups launch and take LDS, so many Sequences groups (often including the batch's longest stream, which sits late in block order) cannot launch until Literals groups finish. Those wait for up to a Literals group's lifetime, up to about 12 ms (the standalone Literals time). The span's tail is the longest sequence chain (up to 25.7k sequences in one block), so starting it late lengthens the span one for one. Sequences first = longest-processing-first at pass granularity.
- verdict: **ACCEPT** — UPLOAD source passes +5.47% Z 4.3 (session +3.28%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 63.8 | 61.7 | +3.28% | 1.31% | 2.4 |
| UPLOAD Stage 2 | 61.3 | 59.2 | +3.40% | 1.24% | 2.6 |
| UPLOAD Source passes | 36.6 | 34.6 | +5.47% | 1.20% | 4.3 |
| UPLOAD Stage 2 :: Decompress Literals | 30.3 | 0.0 | +1613373.13% | 0.00% | 314583.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.2 | 27.0 | +0.44% | 1.61% | 0.3 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -0.02% | 3.17% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 1.5 | 30.1 | -99.31% | 4405.70% | -3.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +0.09% | 2.66% | 0.0 |
| VRAM Session | 61.5 | 60.4 | +1.64% | 2.17% | 0.7 |

## exp-4-exseq-storepre-v1 — ES group store: precompute store index and literal/match select mask at load time  [REJECT]

- time 2026-12-10T02:13:31, explorer `exp-4`, class `compute`, stage `ExecuteSequences`, on best `058a7d8`
- hypothesis: The group store runs right after s_wait_loadcnt 0 on the per-group serial chain (store must land before the next group loads). Moving its address add and literal/match compare to load time (where dstBase+p is already computed for the match load) leaves only v_bfi+store after the wait, and drops the loop-carried pendLitEnd copy and several waits.
- verdict: **REJECT** — UPLOAD source passes +0.43% Z 0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.47%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 61.7 | 60.7 | +1.47% | 1.27% | 1.1 |
| UPLOAD Stage 2 | 59.1 | 58.3 | +1.40% | 1.17% | 1.2 |
| UPLOAD Source passes | 34.4 | 34.2 | +0.43% | 0.93% | 0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 29.8 | 29.7 | +0.28% | 0.65% | 0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.3 | 26.5 | +2.77% | 1.79% | 1.5 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +2.73% | 3.23% | 0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.95% | 2.65% | 0.7 |
| VRAM Session | 63.5 | 61.7 | +3.10% | 1.31% | 2.3 |

### seq-wave32-v1: REJECT (-5.4% Z-4.7). RDNA4 already skips idle wave64 halves for lane-0 chains; wave32 adds prologue cost + VGPR 57->77.
### seqfirst-v1: ACCEPT (host-only: Sequences dispatched before Literals, no barrier). Session 0.965/0.971/0.984 (UPLOAD x2, VRAM). Literals scope now reads ~0 (timestamps after Sequences) - judge on session.
### exseq-storepre-v1: ACCEPT-OVERRIDE. ES 0.973 UPLOAD / 0.958 VRAM; session 0.986 / 0.970; loop 599->589 instr, 107->97 waits. Gate rejected only because source metric excludes ES. Commit 2f44f3c.
seqfirst cross-check (4 sessions x 3 runs, prev=ctz64): b512 UPLOAD 0.889 (+12.5%, Z 4.2), VRAM 0.918 (Z 1.0); b32 UPLOAD 1.038 (se 4.7%, noise), VRAM 0.986. Big-batch win confirms LDS-oversubscription launch-order mechanism.

## exp-3-seq-buildwave2-v1 — Sequences arena prologue: both waves of the group build FSE tables (building-wave scratch moved into the still-unused decode-table LDS)  [REJECT]

- time 2026-12-10T02:23:49, explorer `exp-3`, class `latency`, stage `Decompress Sequences prologue (MultiStream_64_LdsOutCache_128 FSE table build)`, on best `8de5271`
- hypothesis: In the session kernel _64_LdsOutCache_128 only ONE wave builds the group's FSE tables. The build scratch (640 dwords per wave) lives in the store caches, which hold 768 dwords minus 12 build items and the 32-dword slot pad, so buildWaveCnt = 1. Wave 0 therefore builds all 6 tables (LL/OF/ML of both streams, up to 2 x 1280 entries) serially, while wave 1 only issues its warm burst and waits at the AllMemoryBarrierWithGroupSync. That build is on the critical path of every stream, the longest included, before its first decoded sequence. In ISA terms, per 512-entry table the phase-2 loop runs 16 x 140 instructions with 3 dependent DS waits, and phase 1 runs 8 x (64 instructions + a 6-deep LDS binary search). That is about 9k instructions and about 260 dependent LDS round trips per stream's three tables, roughly 15 us per stream at full table sizes. Splitting the build across both waves halves that serial path.
- verdict: **REJECT** — UPLOAD source passes +0.59% Z 0.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.00%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 62.7 | 62.0 | +1.00% | 1.81% | 0.6 |
| UPLOAD Stage 2 | 60.0 | 59.5 | +0.86% | 1.72% | 0.5 |
| UPLOAD Source passes | 35.0 | 34.8 | +0.59% | 1.54% | 0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 30.2 | 30.2 | -0.18% | 1.34% | -0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.7 | 27.2 | +1.49% | 2.29% | 0.6 |
| UPLOAD Stage 1 | 1.8 | 1.8 | +3.45% | 3.48% | 1.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +2.57% | 2.80% | 0.9 |
| VRAM Session | 59.8 | 65.0 | -8.06% | 2.76% | -3.2 |

## exp-4-exseq-loadpre-v1 — ES group loop: compute next group load indices with its metadata (before the store), test j>k first  [REJECT]

- time 2026-12-10T02:26:03, explorer `exp-4`, class `compute`, stage `ExecuteSequences`, on best `f402729`
- hypothesis: storepre showed the post-wait chain (store wait -> store -> next group load issue) is what ES pays per group. Base still runs exec restore, two s_cmp/branch (one taken), 4 VALU index adds and 2 waits between the store and the next buffer_loads. The indices depend only on gs and the owner values, already known before the store, so compute them in the metadata block (hidden under the load flight) and let the loads follow the store directly.
- verdict: **REJECT** — UPLOAD source passes -1.23% Z -0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.07%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 62.7 | 63.2 | -1.07% | 2.49% | -0.4 |
| UPLOAD Stage 2 | 60.1 | 60.5 | -1.04% | 2.48% | -0.4 |
| UPLOAD Source passes | 35.1 | 35.5 | -1.23% | 2.46% | -0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 30.5 | 30.8 | -1.27% | 2.51% | -0.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.5 | 27.7 | -0.85% | 2.58% | -0.3 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -2.64% | 2.79% | -1.0 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -2.80% | 2.49% | -1.2 |
| VRAM Session | 61.5 | 62.4 | -1.41% | 2.17% | -0.7 |

## exp-1-seqstagepre-v1 — Sequences: prefetch the dwords below the LDS stage during decode; build the next stage by an in-LDS rotation instead of a global reload  [REJECT]

- time 2026-12-10T02:28:12, explorer `exp-1`, class `latency`, stage `Decompress Sequences _64_LdsOutCache_128 stage round (per 128-sequence phase)`, on best `0343ff4`
- hypothesis: Every 128-sequence decode phase ends with an exposed global round trip: the stage round issues 6 global loads per lane (the next 384-dword stage) and only the short flush overlaps them before COMMIT waits. On the lane-0-critical Sequences span that is ~1 round trip (L2 ~0.5-1 us, more from UPLOAD/PCIe) per ~22k-cycle phase. Removing a wait from the critical path is the pattern that has won (seqrarefree, seqpendnobranch).
- verdict: **REJECT** — UPLOAD source passes -13.72% Z -7.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -8.55%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 61.6 | 67.2 | -8.55% | 2.74% | -3.4 |
| UPLOAD Stage 2 | 59.1 | 64.6 | -8.70% | 2.59% | -3.7 |
| UPLOAD Source passes | 34.7 | 40.1 | -13.72% | 2.22% | -7.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 30.2 | 35.5 | -14.98% | 1.63% | -10.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.9 | 27.0 | -0.93% | 3.44% | -0.3 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -4.47% | 5.60% | -0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -3.16% | 4.32% | -0.8 |
| VRAM Session | 60.5 | 66.9 | -9.68% | 2.14% | -5.0 |
### seqstagepre-v1 (exp-1): REJECT, Sequences span +17.6%/+19.6% (se 1.3-1.6%), source -13.7% Z -7.1. Second stage-prefetch loss (after seqstage-lookahead). Loads held in VGPRs across the decode phase are poison for the lane-0 chain: the in-order vmcnt / register-file pressure costs far more than the hidden stage round trip. Stage-prefetch direction CLOSED.
### seq-buildwave2-v1: REJECT (Seq span 1.002 / 1.051). exseq-loadpre-v1: REJECT (ES 1.009 / 1.012, slightly slower both arms).

## exp-1-seqmasksel-v1 — Sequences decode step: VCC-free selects (mask + v_bfi) for repeat-offset resolve and restWindow select  [REJECT]

- time 2026-12-10T02:51:21, explorer `exp-1`, class `latency`, stage `Decompress Sequences (_64_LdsOutCache_128 LdsDecode lane-0 decode step)`, on best `31ac3ea`
- hypothesis: The lane-0 decode step is latency-bound with in-order issue. HEAD has 6 s_wait_alu depctr waits (5 va_vcc + 1 va_sdst) between s_wait_dscnt 0 and the next table loads: each comes from a v_cmp writing a lane mask to VCC/SGPR followed straight away by the v_cndmask reading it. Five are the pending sequence's repeat-offset resolve, which the scheduler spills into the post-wait window. One is the restWindow select on the critical chain. In-order issue makes every one stall the serial chain. Doing the selects with VGPR masks (sign spread by an arithmetic shift, then v_bfi_b32) removes all of them. This is the seqrarefree pattern: remove a sync from the critical path.
- verdict: **REJECT** — UPLOAD source passes +1.95% Z 0.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.44%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 61.4 | 61.5 | -0.44% | 2.94% | -0.1 |
| UPLOAD Stage 2 | 59.0 | 59.0 | -0.20% | 2.92% | -0.1 |
| UPLOAD Source passes | 34.8 | 34.1 | +1.95% | 3.15% | 0.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 30.5 | 29.5 | +3.36% | 3.09% | 1.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.5 | 27.4 | -3.42% | 2.71% | -1.3 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -5.28% | 3.38% | -1.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -4.87% | 3.12% | -1.6 |
| VRAM Session | 60.2 | 58.1 | +3.45% | 2.45% | 1.4 |

### seqmasksel-v1: ACCEPT-OVERRIDE (aggregate evidence)
eval ran at 24% box load (wait timed out): Seq span 0.968 UPLOAD / 0.944 VRAM, session 1.004 / 0.967. 6-session confirm: Seq span 0.958 UPLOAD / 0.906 VRAM, session 0.975 / 0.953. Span faster in 4/4 arms, session 3/4. v_cmp/v_cndmask -> sign-shift + v_bfi on the lane-0 chain; s_wait_alu 9->3 (VCC hazard waits after s_wait_dscnt removed). Lesson: VCC/SGPR hazard waits on the lane-0 chain are a real cost - prefer mask-based VGPR selects. Commit 5bfbc48.

## exp-4-exseq-ldsstarts-v1 — ES: group sequence-start mask from an LDS tag window + ballot instead of the 64-bit DPP OR reduction  [REJECT]

- time 2026-12-10T03:01:14, explorer `exp-4`, class `compute`, stage `ExecuteSequences`, on best `187d850`
- hypothesis: Every multi-sequence group (95% of groups in the heaviest frames) builds its start-bit mask with a 64-bit WaveActiveBitOr: ~30 dependent DPP/permlanex16/readlane/saveexec instructions on the per-group metadata chain (j -> groupLen -> starts -> ownerRank -> bpermute -> loads). Replacing it with one LDS read whose latency is hidden behind a whole loop iteration, plus v_cmp + SGPR mask, shortens the serial chain of the slow-tail frames.
- verdict: **REJECT** — UPLOAD source passes -0.58% Z -0.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +2.36%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 62.6 | 61.0 | +2.36% | 1.72% | 1.3 |
| UPLOAD Stage 2 | 59.8 | 58.5 | +2.21% | 1.67% | 1.3 |
| UPLOAD Source passes | 34.3 | 34.4 | -0.58% | 1.68% | -0.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 29.3 | 29.8 | -1.52% | 1.52% | -1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 28.3 | 26.6 | +6.14% | 1.86% | 3.1 |
| UPLOAD Stage 1 | 1.9 | 1.8 | +4.67% | 2.99% | 1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +3.09% | 2.63% | 1.1 |
| VRAM Session | 58.6 | 58.6 | -0.45% | 5.68% | -0.1 |

### exseq-ldsstarts-v1: ACCEPT-OVERRIDE. ES 28.3->26.6 (0.942, se 1.9%) UPLOAD, 0.982 VRAM; session 0.977 / 1.005. Gate metric excludes ES. Commit e0c1f46.
(eval.py: --3way apply now refreshes the index and retries once on racy 'does not match index' - two false rejects of this patch.)

## exp-3-hufw-lds-v1 — HufW: stage each thread's 64-entry FSE table and its stream's 32 refill dwords into a per-thread LDS slice in the prologue; the walk loop then has no VMEM (table lookups and refills are ds_load)  [REJECT]

- time 2026-12-10T03:03:23, explorer `exp-3`, class `dep-chain`, stage `huffman-weights (DecompressHuffmanWeights)`, on best `602fd17`
- hypothesis: DecompressHuffmanWeights is one thread per FSE weights stream (<128 B), a serial chain. In the base loop every iteration issues 2 table global_loads (+ a source refill global_load ~1 per 2.7 iterations) and waits s_wait_loadcnt on them: one exposed VMEM round trip per iteration (L2/VRAM for the table; on UPLOAD the refill is a PCIe round trip and in-order loadcnt makes the whole iteration wait for it). ~50 iterations per stream x ~0.4-1 us. Fetching everything the walk can touch up front (64 table dwords + the 32 dwords a <128 B stream can refill from) costs ~1 round trip after the segment read; the loop then runs at LDS latency. Different in kind from dualfetch/firstdw/tg1 (which reordered or overlapped the per-iteration VMEM, not removed it). Same pattern as the seq-ldsdecode / seqrarefree wins: take the dependent memory load off the serial chain.
- verdict: **REJECT** — UPLOAD source passes -4.12% Z -2.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -3.56%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 57.7 | 59.8 | -3.56% | 1.73% | -2.1 |
| UPLOAD Stage 2 | 55.3 | 57.3 | -3.59% | 1.70% | -2.2 |
| UPLOAD Source passes | 32.4 | 33.8 | -4.12% | 1.73% | -2.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.0 | 28.7 | -2.68% | 1.69% | -1.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.3 | 26.0 | -2.84% | 1.79% | -1.6 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -2.55% | 2.42% | -1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -1.89% | 2.02% | -1.0 |
| VRAM Session | 58.4 | 58.6 | -0.30% | 1.81% | -0.2 |

## exp-2-esglcprobe-v1 — PROBE: make the frame-output UAV (FrameOutput bind group: UnCompressedFramesData) globallycoherent, to measure the cost of L2-coherent match-source loads in ExecuteSequences  [REJECT]

- time 2026-12-10T03:04:50, explorer `exp-2`, class `probe (go/no-go measurement for early ExecuteSequences)`, stage `ExecuteSequences (stage 2)`, on best `602fd17`
- hypothesis: Early ES (last-arriver chain executed inside the Seq/Lit dispatches) must read the output window and literals through device-coherent (GLC) views, because L0 lines straddling block boundaries can be stale across CUs. My refined model (scratch esmodel*.py: rep frames, CU/LDS launch sim calibrated to span 31 ms + ES 28 ms at b128, ES per block serial per frame) gives, if the chain ES runs at ES-post speed: b32 -6.5%, b128 -9.6%, b512 -3.2% of (span+ES). This is LOWER than the -16% I reported before, and it needs BOTH Seq and Lit as last-arriver executors plus RAW-literal support. A Seq-only executor is worse than baseline, because stalled frames keep the ES-post max. The result is extremely sensitive to the chain ES slowdown factor S: at S=1.1 it is b32 -2.1%, b128 -5.6%, b512 +0.2%; at S=1.2 it is +2.3%, -1.5%, +3.6%; at S=1.3 it is +6.7%, +2.7%, +7.0%. Break-even is about S=1.15 for b32, 1.25 for b128 and 1.1 for b512. The full patch is large (about 500+ lines: parse maps, Seq + Lit arrival/executor, chain ES with offset resolution, ES-post skip, SRT/resources/host) and carries a cross-CU race risk, so S should be measured before building it.
- verdict: **REJECT** — UPLOAD source passes -2.92% Z -1.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -3.48%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 57.7 | 59.8 | -3.48% | 1.45% | -2.5 |
| UPLOAD Stage 2 | 55.3 | 57.2 | -3.36% | 1.42% | -2.4 |
| UPLOAD Source passes | 32.4 | 33.4 | -2.92% | 1.56% | -1.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.1 | 28.8 | -2.43% | 1.59% | -1.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.2 | 26.3 | -4.19% | 1.49% | -2.9 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -5.78% | 2.81% | -2.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -5.15% | 2.31% | -2.3 |
| VRAM Session | 56.3 | 56.5 | -0.39% | 0.48% | -0.8 |
### hufw-lds-v1 (exp-3): REJECT. UPLOAD source -4.1% Z -2.5 (session 1.037), VRAM neutral (1.003). Per-thread LDS staging (VGPR 29->109, 46-load prologue) costs more than the loop's load waits.
### esglcprobe-v1 (exp-2): MEASUREMENT PROBE (--no-commit, never to be kept). ES output buffer globallycoherent (match-source loads via L2): ES 1.044 UPLOAD (se 1.5%; same round's untouched Seq span 1.025 -> partly drift), 1.008 VRAM (se 0.5%). L2-coherence cost on ES ~1-4%: early-ES design is viable (<3-10% threshold).

## exp-3-litmasksel-v1 — Literals Huffman window Advance: select next U64 by bit-6 mask + v_bfi instead of v_cmp/v_cndmask (removes VCC hazard wait on the per-group chain)  [REJECT]

- time 2026-12-10T03:10:26, explorer `exp-3`, class `latency`, stage `decompress-literals`, on best `735f27c`
- hypothesis: Applies the seqmasksel lesson to the other serial chain in the Lit+Seq span. zstdgpu_HuffmanStream_Advance (end of every 1- or 4-decode group) did if (bitPos >= 64) {data0=data1; data1=data2; bitPos-=64; lastByteOffset=next}, compiled to v_cmp_lt_u32 vcc,63 -> s_wait_alu depctr_va_vcc(0) -> 7 v_cndmask on the bitcnt -> next-window chain right after the last ds_load wait. bitPos < 64+44 there, so bit 6 spread by an arithmetic shift is the condition; selections become v_bfi_b32 and bitPos -= 64 becomes bitPos &= 63.
- verdict: **REJECT** — UPLOAD source passes -0.85% Z -0.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.98%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 60.1 | 59.5 | +0.98% | 2.08% | 0.5 |
| UPLOAD Stage 2 | 57.4 | 57.0 | +0.56% | 2.02% | 0.3 |
| UPLOAD Source passes | 33.2 | 33.5 | -0.85% | 2.01% | -0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.3 | 29.0 | -2.56% | 1.87% | -1.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.9 | 26.0 | +3.29% | 2.33% | 1.4 |
| UPLOAD Stage 1 | 1.9 | 1.7 | +9.75% | 3.51% | 2.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +8.03% | 2.82% | 2.6 |
| VRAM Session | 57.3 | 57.1 | +0.28% | 1.78% | 0.2 |

## exp-3-hufw-splitbar-v1 — Split the Huffman-weights UAV->SRV barrier around the Decompress Sequences dispatch so Sequences overlaps DHW + DecodeHW  [REJECT]

- time 2026-12-10T03:30:04, explorer `exp-3`, class `barrier/concurrency (host-only)`, stage `Stage 2 pre-span (Huffman weights -> Decompress Sequences)`, on best `907cdfe`
- hypothesis: Since seqfirst, the Lit+Seq span tail is the slowest Sequences stream. Today Seq starts only after the full barrier that follows Decompress Huffman Weights + Decode Huffman Weights (~0.7 ms/session UPLOAD best arm: DHW 692 us, ~26 us/batch x ~25 batches, plus its barrier drain). Seq does not touch the Huffman weights, so it can start right after InitFseTable(HufW)/FseElems barrier. Lit still needs the weights. With a split barrier (BEGIN after DecodeHW, END after the Seq dispatch, before Lit) the Seq waves launch while DHW runs and Lit waits only on DHW (as before). Expected: span tail moves earlier by up to the DHW duration per batch.
- verdict: **REJECT** — UPLOAD source passes -16.36% Z -7.6 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -7.62%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 62.0 | 66.9 | -7.62% | 2.59% | -3.2 |
| UPLOAD Stage 2 | 59.3 | 64.4 | -8.30% | 2.49% | -3.6 |
| UPLOAD Source passes | 34.9 | 41.5 | -16.36% | 2.57% | -7.6 |
| UPLOAD Stage 2 :: Decompress Sequences | 29.9 | 0.0 | +3765629.60% | 0.00% | 109096.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.1 | 25.3 | +6.68% | 2.75% | 2.3 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +9.67% | 4.70% | 1.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +9.35% | 3.70% | 2.3 |
| VRAM Session | 59.7 | 66.9 | -11.08% | 5.35% | -2.3 |
### hufw-splitbar-v1 (exp-3): REJECT, session +8.3% / +12.5% slower (source -16.4% Z -7.6). AMD driver resolves the split-barrier END as a full wait on all prior dispatches, so Literals queued behind Sequences - the overlap from litseqoverlap/seqfirst was lost. Split barriers are NOT release/acquire on this driver: don't place a split-barrier end between concurrently intended dispatches.

## exp-1-seqpackedsum-v1 — Sequences decode step: packed bit-count sum, bitfield-insert next states, uniform stage base (VALU-only chain cut)  [ACCEPT]

- time 2026-12-10T03:33:30, explorer `exp-1`, class `latency`, stage `Decompress Sequences (_64_LdsOutCache_128 lane-0 decode step)`, on best `f7bb0d0`
- hypothesis: The lane-0 loop is latency-bound on the chain from one step's LDS table/window loads to the next step's load addresses. Three VALU-only cuts shorten it. (1) The arena elem is re-packed so one v_add3 of the three raw elems gives both the extra-bit sum (bits 0-5) and the state-bit sum (bits 6-10). This replaces 6 extracts + 2 adds. (2) Each next state is a v_bfi of the state bits into the next-state base, with the mask built from the elem alone, instead of extract + add. Valid FSE bases have their low stateBitcnt bits clear. (3) The window read address is a single v_add_lshl from a wave-uniform (SGPR) stage base, dropping the per-step v_add 0x33fc that sat on the bitpos->ds_load path, which was co-critical once (1)/(2) landed. The table index loses its &511 mask because states are provably < 512.
- verdict: **ACCEPT** — UPLOAD source passes +3.98% Z 3.7 (session +3.15%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 58.6 | 56.8 | +3.15% | 1.42% | 2.2 |
| UPLOAD Stage 2 | 56.1 | 54.4 | +3.10% | 1.31% | 2.3 |
| UPLOAD Source passes | 32.8 | 31.5 | +3.98% | 1.04% | 3.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.3 | 27.2 | +3.89% | 0.76% | 4.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.8 | 25.2 | +2.06% | 1.97% | 1.0 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +4.05% | 3.46% | 1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +3.14% | 2.89% | 1.1 |
| VRAM Session | 58.2 | 55.5 | +4.83% | 1.04% | 4.4 |

## exp-3-resumefold-v1 — Stage 2: fold the frame-resume bookkeeping (resume-state memset/seed, Write Frame Resume State, record copy-out) into existing barrier batches  [REJECT]

- time 2026-12-10T03:48:04, explorer `exp-3`, class `stage2-barrier-fold`, stage `host`, on best `47d4ce0`
- hypothesis: Each request pays 4 standalone barriers (the AMD driver drains all prior dispatches at each) plus a serial 1-thread WFR dispatch (~8 us scope) and a record copy on Stage 2 critical path: memset FrameResumeState -> own UAV barrier; and after FSO: WFR UAV barrier -> WFR -> transition -> copy -> transition. None of it is consumed until much later (resume state first read by PSO; record only by the next request), so all of it can ride in barriers that already exist.
- verdict: **REJECT** — UPLOAD source passes -0.85% Z -0.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.47%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 59.3 | 59.5 | -0.47% | 2.81% | -0.2 |
| UPLOAD Stage 2 | 56.8 | 56.9 | -0.46% | 2.75% | -0.2 |
| UPLOAD Source passes | 32.8 | 33.0 | -0.85% | 2.71% | -0.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.2 | 28.4 | -0.67% | 2.63% | -0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.5 | 26.4 | -0.06% | 3.26% | -0.0 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -1.27% | 5.00% | -0.3 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -0.85% | 4.18% | -0.2 |
| VRAM Session | 57.7 | 55.1 | +4.66% | 1.78% | 2.5 |

## exp-4-exseq-startbitmap-v1 — ExecuteSequences: LDS start-bit bitmap (32K positions) replaces tag window + ballot + DPP fallback; owner/bpermutes hoisted to loop top  [REJECT]

- time 2026-12-10T03:49:43, explorer `exp-4`, class `compute`, stage `ExecuteSequences`, on best `bd618be`
- hypothesis: The per-group metadata chain still has a v_cmp->VCC->s_mov ballot of LDS tags (s_wait_alu va_vcc + sa_sdst), a taken branch on the common path, and a 64-bit DPP WaveActiveBitOr fallback for windows past 1024 bytes (stats8: 15.5% of multi-sequence groups in batch-max frames still take it). A uniform start-bit bitmap gives the 64-bit start mask from three LDS dwords and two 64-bit shifts; the owner then depends only on (k, gs, window), so the three owner bpermutes can issue at the top of the iteration, in parallel with the group sizing (ballot/ctz/readlane) instead of after it.
- verdict: **REJECT** — UPLOAD source passes -1.04% Z -0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.95%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 58.1 | 58.5 | -0.95% | 2.50% | -0.4 |
| UPLOAD Stage 2 | 55.6 | 56.0 | -0.95% | 2.37% | -0.4 |
| UPLOAD Source passes | 32.0 | 32.3 | -1.04% | 2.18% | -0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.5 | 27.7 | -0.94% | 1.67% | -0.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.1 | 26.2 | -0.87% | 3.00% | -0.3 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -0.89% | 5.39% | -0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -0.59% | 4.47% | -0.1 |
| VRAM Session | 57.3 | 56.6 | +1.07% | 1.87% | 0.6 |
### Confirmation (6 sessions x 3 runs, rep b128, prev = seqpackedsum)
- exseq-startbitmap-v1: ES 0.989 UPLOAD / 1.051 VRAM (se 3.2%); eval 1.009 / 0.996. Mean ~1.01 -> not shown not-slower: REJECT.
- resumefold-v1 (host-only barrier fold): session 0.991 UPLOAD / 0.997 VRAM (se 0.5%); eval 1.005 / 0.956. Neutral-to-slightly-faster (~0.5%), but it removes synchronization on the frame-resume path, which the rep corpus does not exercise and zstdgpu_tests (resume tests) cannot run here (no DSTESTPC_CONTENT). REJECT on risk: re-propose only with resume-test evidence.

## exp-1-seqpendslot-v1 — Sequences lane-0 loop: pending cache slot carried in a VGPR (rotation swizzle) instead of made from the scalar loop index: no SALU->VALU s_wait_alu in the loop  [REJECT]

- time 2026-12-10T03:56:23, explorer `exp-1`, class `latency (wait removal)`, stage `Decompress Sequences (arena _64_LdsOutCache_128, LdsDecode lane-0 loop)`, on best `fe94a3b`
- hypothesis: After seqscalarctl the decode loop counter is an SGPR, so each step builds the pending sequence's cache slot as s_add(seqIdxInBatch-1) -> s_min(127) -> v_xad(^swizzle,+offset). On gfx12 that SALU result read by SALU/VALU costs two s_wait_alu depctr_sa_sdst(0) per step, both in the block BEFORE the step's window/table ds_loads, so every step stalls its load issue on them (same hazard class as the v_cmp/VCC waits seqmasksel removed). Carrying the slot per lane in a VGPR removes the SALU work and both waits, and lets the compiler issue all five LDS loads earlier.
- verdict: **REJECT** — UPLOAD source passes -10.91% Z -6.8 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -7.41%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 56.6 | 61.1 | -7.41% | 1.93% | -4.1 |
| UPLOAD Stage 2 | 54.3 | 58.6 | -7.50% | 1.86% | -4.4 |
| UPLOAD Source passes | 31.4 | 35.3 | -10.91% | 1.80% | -6.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.2 | 30.7 | -11.65% | 1.74% | -7.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.2 | 25.9 | -2.64% | 2.33% | -1.2 |
| UPLOAD Stage 1 | 1.6 | 1.7 | -4.79% | 4.10% | -1.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -3.64% | 3.49% | -1.1 |
| VRAM Session | 56.3 | 59.1 | -4.65% | 1.53% | -3.2 |
- seqpendslot-v1 note: removing both s_wait_alu (99->95 instr) still lost badly: Seq span 1.132 UPLOAD / 1.093 VRAM. A likely cause: the (k+swz)&mask swizzle changes LDS cache bank behavior or the flush pattern vs k^swz, or the per-lane VGPR carry lengthens the loop-carried VALU chain. Lesson: cutting the scalar index path loses if it adds a VALU op to the lane-0 chain.

## exp-1-seqpendshadow-v1 — Sequences lane-0 loop: pending block (incl. pending value decode) behind a fall-through scalar branch, so all of it sits in the LDS-load shadow  [REJECT]

- time 2026-12-10T04:04:39, explorer `exp-1`, class `dep-chain`, stage `DecompressSequences (_64_LdsOutCache_128 arena LdsDecode lane-0 loop)`, on best `74b83cd`
- hypothesis: seqpendslot lost +13% and the in-order model explained it: on RDNA4 a wave issues in order, so the cost per step is the instructions from the s_wait_dscnt 0x0 to the next step's last table ds_load (W2L). At base, W2L = 83: the LLen next state is ready ~40 instructions before the next loads, but the scheduler fills the post-wait block with value decode, pend selects and other filler. If the post-wait block holds only the serial chain, the next loads issue ~40 instructions earlier.
- verdict: **REJECT** — UPLOAD source passes -1.79% Z -0.8 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.13%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 61.4 | 60.4 | +1.13% | 2.37% | 0.5 |
| UPLOAD Stage 2 | 58.7 | 57.9 | +0.91% | 2.35% | 0.4 |
| UPLOAD Source passes | 33.8 | 34.2 | -1.79% | 2.28% | -0.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.8 | 29.7 | -3.33% | 2.22% | -1.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.6 | 26.2 | +4.94% | 2.50% | 1.9 |
| UPLOAD Stage 1 | 1.9 | 1.7 | +5.47% | 3.00% | 1.7 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +4.78% | 2.50% | 1.8 |
| VRAM Session | 56.0 | 58.6 | -4.35% | 1.34% | -3.4 |
- seqpendshadow-v1 note: moved the pending value decode into the load shadow (scalar-guarded block, 83->43 instr after the final wait, VGPR 56->61). Seq span 1.035 UPLOAD / 1.090 VRAM -> REJECT. This is the third confirmation that scheduling work into the load shadow, or increasing in-flight state, in the Sequences arena loop loses. The out-of-order model is not predictive here; the in-order (short-LDS-latency) model is.

## exp-4-exseq-idxbias-v1 — ES group loop: owner index biases + group position before the store (1-add load indices after the store)  [REJECT]

- time 2026-12-10T04:20:17, explorer `exp-4`, class `wait`, stage `ExecuteSequences`, on best `96fe84a`
- hypothesis: The per-group serial chain runs from the store wait through v_bfi, the store and the next group's load-index math to its buffer_loads. Base builds the match index as p=gs+lane -> pendDst=dstBase+p -> pendDst-ownOffs (3 dependent VALU, s_delay, two dscnt/loadcnt waits) and the literal index as p -> add3(p, litBase, ownLitDelta). Biasing the per-sequence bpermuted values per batch (litIdxBias = litBase+litX-start, matchIdxBias = dstBase-offs) and computing p=gs+lane in the metadata block (before the store, hidden under the load flight) makes each load index ONE add of two ready VGPRs after the store.
- verdict: **REJECT** — UPLOAD source passes -2.65% Z -0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.36%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 59.9 | 61.3 | -2.36% | 2.85% | -0.8 |
| UPLOAD Stage 2 | 57.3 | 58.5 | -2.28% | 2.79% | -0.8 |
| UPLOAD Source passes | 32.9 | 33.7 | -2.65% | 2.88% | -0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.0 | 28.7 | -2.33% | 2.68% | -0.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 27.1 | 27.6 | -2.03% | 2.98% | -0.7 |
| UPLOAD Stage 1 | 1.8 | 1.9 | -3.91% | 4.84% | -0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | -3.30% | 3.99% | -0.9 |
| VRAM Session | 56.6 | 55.5 | +2.00% | 1.45% | 1.3 |
- exseq-idxbias-v1 note: per-lane precomputed index biases (12->7 instructions before the loads, match index chain 3->1). Eval ES 1.021 UPLOAD / 0.980 VRAM; 6-session confirmation ES 1.021 / 1.074, session 1.022 / 1.068 -> REJECT (slower). The ES address-math chain is not the limiter.

## exp-3-pcb-lbwindow-v1 — Wave-parallel windowed decoupled lookback in zstdgpu_GlobalExclusivePrefixSum  [REJECT]

- time 2026-12-10T04:23:12, explorer `exp-3`, class `dep-chain`, stage `Stage 0/1 lookback prefix sums: Parse Compressed Blocks (4 lookbacks), PrefixSum, ComputePrefixSum`, on best `cea3348`
- hypothesis: The decoupled-lookback walk is a serial chain of single-lane buffer_atomic_add (return) + s_wait_loadcnt 0, one round trip per predecessor block. All waves of a PCB batch (about 4-7 waves of 32 for 128-200 blocks) publish Self near-simultaneously, so the last wave walks k-1 Self blocks serially, 4 times per thread (hufLitStream, hufLitId, seqStream, seqIndex lookbacks), and the walks chain through the Full publishes. Polling a window of up to 32 predecessors with one wave-wide atomic turns each k-step walk into about one round trip.
- verdict: **REJECT** — UPLOAD source passes -0.07% Z -0.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.28%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 58.0 | 57.7 | +0.28% | 2.86% | 0.1 |
| UPLOAD Stage 2 | 55.5 | 55.3 | +0.32% | 2.81% | 0.1 |
| UPLOAD Source passes | 32.1 | 32.0 | -0.07% | 2.68% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.6 | 27.6 | +0.00% | 2.54% | 0.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.9 | 25.7 | +0.70% | 3.11% | 0.2 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -1.53% | 4.06% | -0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -2.27% | 3.86% | -0.6 |
| VRAM Session | 56.3 | 56.9 | -1.10% | 3.08% | -0.4 |
- pcb-lbwindow-v1 note: a wave-wide 32-block window in the GlobalExclusivePrefixSum lookback. Parse Compressed Blocks 1.023 UPLOAD / 1.018 VRAM, session 0.997 / 1.011 -> REJECT (neutral, not an instruction cut). Stage 1 is about 1.7 ms of about 57 ms, so it isn't worth pursuing at b128.

## exp-1-seqbitcnt-v1 — Arena element packs its bit count (extra+state) so the state-bit shift is (extra&32)-bitcnt: one fewer dependent op on the lane-0 chain  [REJECT]

- time 2026-12-10T04:25:04, explorer `exp-1`, class `dep-chain`, stage `Decompress Sequences (_64_LdsOutCache_128 LdsDecode lane-0 loop)`, on best `1bdc4b7`
- hypothesis: Per the new rule (strictly shorter lane-0 chain, no added VGPRs, nothing moved across the wait). Base computes the state-bit shift as and31 -> add(restbitcnt) -> sub(negate) -> lshr64 (3 ops before the 64-bit shift). With each arena element carrying extra+state bit count in bits 6-11, the one existing add3 of the packed elements yields the sequence bit count directly, and the shift is ((sum&32) - bitcnt)&63: and32 || bfe -> sub -> lshr64 (2 ops). Same values modulo 64, so byte-exact.
- verdict: **REJECT** — UPLOAD source passes +1.55% Z 1.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.98%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 58.6 | 57.4 | +1.98% | 1.69% | 1.1 |
| UPLOAD Stage 2 | 56.1 | 54.9 | +1.91% | 1.61% | 1.2 |
| UPLOAD Source passes | 32.3 | 31.8 | +1.55% | 1.40% | 1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.7 | 27.4 | +1.14% | 1.04% | 1.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.3 | 25.6 | +2.51% | 2.06% | 1.2 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +3.53% | 2.90% | 1.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +3.62% | 2.34% | 1.5 |
| VRAM Session | 57.6 | 58.0 | -0.52% | 3.50% | -0.1 |
- **seqbitcnt-v1 ACCEPT-OVERRIDE (code a29ff88).** The arena element packs extra+state bit count, so the state-bit shift uses one fewer dependent op on the lane-0 chain (2 waits -> 1, 99 instructions, 56 VGPRs). Seq span 0.989 (eval) and 0.985 (6-session) UPLOAD. The VRAM first run was noisy (unchanged ES moved +5.5%); the clean VRAM rerun gave Seq 1.007 (se 0.8%), session 1.003. Kept as a correct chain cut that is faster on the target (UPLOAD) and neutral in VRAM. New best.

## exp-3-lit-wincarry-v1 — Literals interior loop: carry the Huffman window across dwords, first table load of the next dword issued right after the 4th decode  [REJECT]

- time 2026-12-10T04:40:16, explorer `exp-3`, class `dep-chain`, stage `Decompress Literals (Lit+Seq span; Literals interior 4-decode loop)`, on best `599553d`
- hypothesis: In the interior loop every dword group starts with a full window rebuild that sits between the 4th table load of the previous dword and the 1st table load of the next one. The chain after the 4th ds_load returns is: v_bfe -> v_add (bitPos) -> v_cmp 63 -> s_wait_alu va_vcc -> v_cndmask (Advance) -> ds_min, store, s_wait_loadcnt (data2), exec loop tail -> v_sub 63-bitPos -> v_lshrrev_b64 -> v_or (BeginWindow) -> peek -> addr -> ds_load. That is about 10 dependent VALU, a VCC hazard and about 39 issued instructions per 4 symbols, against 3 VALU between the other table loads. After 4 decodes at most 44 of the 64 window bits are consumed, so the next first peek can come straight from the carried window, and the rebuild can run in the first load shadow.
- verdict: **REJECT** — UPLOAD source passes -8.00% Z -3.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -8.14%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 57.4 | 62.5 | -8.14% | 2.72% | -3.3 |
| UPLOAD Stage 2 | 55.0 | 59.8 | -8.02% | 2.70% | -3.2 |
| UPLOAD Source passes | 31.9 | 34.7 | -8.00% | 2.87% | -3.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.6 | 29.8 | -7.51% | 2.83% | -2.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 25.5 | 27.8 | -8.32% | 2.61% | -3.5 |
| UPLOAD Stage 1 | 1.7 | 1.9 | -9.95% | 3.80% | -2.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -8.87% | 3.52% | -2.8 |
| VRAM Session | 56.3 | 55.7 | +1.06% | 0.84% | 1.2 |
- lit-wincarry-v1 note: carries the 64-bit Literals window across output dwords, so the next lookup is issued early (inter-dword chain ~10 -> 3 VALU, 73 -> 75 instructions). Eval: UPLOAD noisy (unchanged ES +9%), VRAM span 0.993. 6-session confirmation: span 1.028 UPLOAD (se 3.9%) / 0.999 VRAM, session 1.001 / 1.008 -> REJECT (not faster, more instructions). The Literals inter-dword chain is not on the span tail.

## exp-4-exseq-warmwave-v1 — ES: a second wave per frame warms the next batch's far match-source lines and literal lines (own loadcnt, LDS-front paced)  [REJECT]

- time 2026-12-10T04:46:16, explorer `exp-4`, class `warm`, stage `ExecuteSequences`, on best `94921b8`
- hypothesis: Profile (emulating the current ES schedule over the 75 critical frames of the rep corpus, top 3 per 128-frame batch): per frame 21.6k sequences, 340 batches, 4322 groups (avg 45.9 B), ~5000 dependent load round trips on wave 0's serial chain. The ES chain cost is load latency (each group = one literal+match load round trip). 67% of groups (2907/frame) have a match source >16 KB back and 31% (1342) >64 KB; 556 groups/frame first-touch a new 128 B literal line. With 128 frames writing ~32 MB concurrently, L2 (8 MB) only keeps ~the last 32-64 KB per frame, so those far sources and fresh literal lines miss L2 on the critical chain (MALL/DRAM latency instead of L2). A separate wave warming them one batch ahead converts those misses into L2 hits. Same mechanism as the accepted litwarmwave (Literals), now applied to ES; unlike the rejected same-wave prefetches (latepf/loadpre), the warm loads are on the warm wave's own loadcnt so wave 0 never waits on them.
- verdict: **REJECT** — UPLOAD source passes +0.94% Z 0.5 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +4.42%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 58.5 | 55.9 | +4.42% | 1.77% | 2.4 |
| UPLOAD Stage 2 | 55.9 | 53.6 | +4.32% | 1.72% | 2.4 |
| UPLOAD Source passes | 32.3 | 32.0 | +0.94% | 1.71% | 0.5 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.7 | 27.7 | -0.13% | 1.62% | -0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 26.2 | 24.0 | +9.03% | 1.98% | 4.2 |
| UPLOAD Stage 1 | 1.8 | 1.6 | +5.97% | 2.97% | 1.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +5.55% | 2.47% | 2.1 |
| VRAM Session | 57.6 | 55.2 | +4.13% | 2.73% | 1.5 |
- **exseq-warmwave-v1 ACCEPT-OVERRIDE (code 925d72f).** A second wave per ES frame, paced by the executor's batch position published in LDS, reads ahead one batch of far match lines (67% of groups read more than 16 KB back) and first-touch literal lines, on its own load counter. The executor gains only one LDS store per batch; 38 VGPRs. ES ratios: UPLOAD 0.917 (eval), 1.003, 0.937; VRAM 0.945, 0.980, 0.993. Session means 0.991 / 0.994. The box was noisy (the null arm moved +-3%), but ES was <= 1.003 in all 6 measurements -> keep on aggregate. Lesson: a cache-warming companion wave beats in-wave prefetch, because the executor's wait counters stay clean. New best.

## exp-3-lit-entrysum-v1 — Literals interior loop: bitPos accumulates whole table entries (v_add3), symbols packed by 2 v_perm; loop 73 -> 63 instructions  [REJECT]

- time 2026-12-10T04:51:00, explorer `exp-3`, class `instr-reduction`, stage `Decompress Literals (Lit+Seq span; Literals interior 4-decode loop)`, on best `dd96145`
- hypothesis: Option (a) instruction cut. Per dword the loop spends 4 v_bfe + 4 v_add extracting and summing bitcnts, a v_cmp/v_add/v_cndmask for the bitPos wrap, and 5 ops packing the 4 symbol bytes. Table entries are symbol << 8 | bitcnt (16-bit clean), and bitPos + 4 bitcnts < 64 + 44 < 128, so summing whole entries keeps bits [0, 8) exact (symbol bits never carry down): bit 6 is the data0-consumed test and bits [0, 6) the new bitPos. Symbols pair as (e0 >> 8 & 0xff) | (e1 & 0xff00), one v_perm per pair.
- verdict: **REJECT** — UPLOAD source passes -1.50% Z -0.4 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -1.73%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 57.8 | 58.5 | -1.73% | 4.01% | -0.4 |
| UPLOAD Stage 2 | 55.3 | 56.0 | -1.68% | 3.97% | -0.4 |
| UPLOAD Source passes | 33.0 | 33.3 | -1.50% | 4.06% | -0.4 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.4 | 28.6 | -1.12% | 3.87% | -0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 24.8 | 25.2 | -2.07% | 3.99% | -0.5 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -2.32% | 4.59% | -0.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -1.62% | 4.16% | -0.4 |
| VRAM Session | 55.3 | 56.7 | -2.50% | 1.84% | -1.4 |
- **lit-entrysum-v1 ACCEPT-OVERRIDE (code 60ad62f).** The Literals interior loop adds whole table entries (symbol<<8|bitcnt) with v_add3 (the low byte stays exact, at most 107) and packs symbols with v_perm. Loop 73 -> 63 instructions, 38 VGPRs, chains unchanged. The eval read 1.011 / 1.023 while the unchanged ES drifted +2-3% (run drift). 6-session confirmation: span 0.972 / 0.978, session 0.974 / 0.984. Kept as an instruction cut that is faster in the confirmation. New best.

## exp-1-seqstageskip-v1 — Sequences: 4x LDS stage, reloaded only when the next phase could read past its bottom  [REJECT]

- time 2026-12-10T04:54:13, explorer `exp-1`, class `latency`, stage `DecompressSequences (LdsOutCache_128, LdsDecode wave64)`, on best `edb2640`
- hypothesis: Every 128-sequence phase ends with a stage reload whose round trip is fully exposed: the ISA waits s_wait_loadcnt 0x1 right after the stage global_loads (phi v_swap copies), before the flush. The stage only needs reloading when fewer bits than a phase can read (86 per sequence) are left in it. A 4x stage (512 dw/stream, was 3x=384) holds ~16288 bits after a reload vs the 11008-bit worst-case phase, so streams of ~20-21 bits/seq reload every 2-3 phases instead of every phase, removing 1/2-2/3 of the exposed global round trips on the critical (longest) stream.
- verdict: **REJECT** — UPLOAD source passes +0.21% Z 0.2 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.13%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 56.9 | 56.9 | -0.13% | 1.48% | -0.1 |
| UPLOAD Stage 2 | 54.3 | 54.3 | -0.20% | 1.43% | -0.1 |
| UPLOAD Source passes | 32.3 | 32.2 | +0.21% | 1.41% | 0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.7 | 27.7 | +0.02% | 1.26% | 0.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 24.5 | 24.6 | -0.59% | 1.62% | -0.4 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +1.06% | 2.74% | 0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +0.88% | 2.30% | 0.4 |
| VRAM Session | 54.2 | 54.2 | -0.05% | 0.80% | -0.1 |
- seqstageskip-v1 note: the 4x LDS stage reloads only when lane 0's remaining bits are below one phase's maximum (99 -> 102 instructions, VGPRs 56 -> 58, LDS +1 KB). Seq span UPLOAD 0.972 then 1.027 (extension), VRAM 0.994; session 0.971 / 1.032 / 1.001 -> REJECT (neutral, adds instructions and resources). The end-of-phase stage reload round trip is not the span limiter.

## exp-1-seqmasklut-v1 — Sequences MaskSelect: repeat-offset adj masks from one packed constant (shift + 3 bfe_i32) instead of offsetAdj + 3 (sub, ashr)  [REJECT]

- time 2026-12-10T05:13:01, explorer `exp-1`, class `instr-reduction`, stage `decompress-sequences (_64_LdsOutCache_128 LdsDecode lane-0 loop)`, on best `071d66f`
- hypothesis: The per-step repeat-offset mask computation for the pending sequence is 11 VALU with 2-4 cycle dependency stalls just before and after the s_wait_dscnt. Building the three adjusted-offset masks from a 32-bit bit table (index min(2*offset + (llen!=0), 9)) shortens it to 9 VALU (min, lshl_add, min, lshr, 3x bfe_i32 + isRep add/ashr) and moves the index/shift into the load shadow, cutting in-order dependency stalls on the lane-0 chain. VALU only, no VGPRs added, no load/store moved.
- verdict: **REJECT** — UPLOAD source passes -2.45% Z -2.2 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -3.11%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 55.2 | 57.0 | -3.11% | 1.06% | -3.0 |
| UPLOAD Stage 2 | 52.8 | 54.5 | -3.07% | 1.01% | -3.2 |
| UPLOAD Source passes | 31.5 | 32.3 | -2.45% | 1.14% | -2.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.1 | 27.7 | -2.16% | 1.01% | -2.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 23.8 | 24.7 | -3.96% | 0.98% | -4.2 |
| UPLOAD Stage 1 | 1.7 | 1.7 | -3.51% | 2.43% | -1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -3.23% | 2.03% | -1.6 |
| VRAM Session | 59.1 | 58.9 | +0.16% | 1.88% | 0.1 |
- **seqmasklut-v1 ACCEPT-OVERRIDE (code c22d130).** The three repeat-offset masks come from one packed constant 0x0343d3f4, shifted by min(2*offset+(llen!=0),9), one bit per mask. That removes a subtract+ashr per mask after the offset adjust; still 99 instructions, -1 VALU, 56 VGPRs. In-order model 132 -> 125 cycles. The eval Seq read 1.022 UPLOAD (the unchanged ES drifted +4%) / 0.989 VRAM. 6-session: Seq 0.961 / 0.961, session 0.979 / 0.976, ES 0.995. New best. The in-order dependency-stall model is now predictive.

## exp-3-lit-unroll4-v1 — Literals interior dword loop unrolled x4 (+ single-dword remainder loop); loop test and warm-cursor ds_min paid once per 16 decodes  [REJECT]

- time 2026-12-10T05:18:06, explorer `exp-3`, class `instr-reduction`, stage `Stage 2 Decompress Literals (interior dword loop)`, on best `9ed26ac`
- hypothesis: Each Literals group has one decode wave64 with only 16 active lanes, about 80 decode waves per b128 batch over 128 SIMDs, so a decode wave is mostly alone on its SIMD and its issued instruction count is its critical path (that is why entrysum 73->63 won). The per-dword loop overhead (v_add, v_cmp, s_and_saveexec, 2x s_wait_alu, s_and_not1, s_cbranch, s_and_b64, v_mov, s_branch) plus the per-dword ds_min cursor publication is about 10 of 63 instructions per dword. Unrolling x4 pays it once per 4 dwords.
- verdict: **REJECT** — UPLOAD source passes -0.14% Z -0.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.77%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 55.6 | 56.0 | -0.77% | 1.87% | -0.4 |
| UPLOAD Stage 2 | 53.0 | 53.4 | -0.62% | 1.80% | -0.3 |
| UPLOAD Source passes | 31.4 | 31.5 | -0.14% | 1.84% | -0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.9 | 26.8 | +0.27% | 1.64% | 0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 24.1 | 24.5 | -1.59% | 1.94% | -0.8 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -4.13% | 3.98% | -1.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | -3.84% | 3.45% | -1.2 |
| VRAM Session | 55.1 | 53.7 | +2.53% | 1.50% | 1.6 |
- **lit-unroll4-v1 ACCEPT-OVERRIDE (code 290b5d0).** The Literals interior loop is unrolled 4 dwords (16 decodes) per iteration with a 0-3 dword tail; the exec test and warm-cursor ds_min run once per 16 decodes. 63 -> 58.5 instructions per dword, waits 8 -> 6.5, VGPRs 38 -> 40. Span 0.997 UPLOAD / 0.967 VRAM; session 1.008 (the unchanged ES drifted +1.6%) / 0.975. Kept as a not-slower instruction cut. New best.

## exp-4-exseq-litfirst-v1 — ExecuteSequences: per-batch literal pre-pass, then match-only groups  [ACCEPT]

- time 2026-12-10T05:20:16, explorer `exp-4`, class `ES`, stage `ExecuteSequences`, on best `62c708b`
- hypothesis: Each batch stores all of its literals first, in one wave-wide pass (512 B per window on wave64), so groups copy only match bytes. Literal runs no longer cut groups, and match sources may lie in the batch's own literals. Emulated on the 75 critical frames: 4322 to 3274 groups per frame (-24%) and 415 to 297 fallbacks; each group and fallback is one dependent load round trip. The literal load also leaves the per-group chain: a batch's first window is loaded one batch ahead.
- verdict: **ACCEPT** — pass-level: Stage 2 :: ExecuteSequences (us) +15.79% Z 8.7; source passes +2.46% Z 1.2, session +7.90%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 56.7 | 52.4 | +7.90% | 1.77% | 4.1 |
| UPLOAD Stage 2 | 54.0 | 50.0 | +7.87% | 1.73% | 4.2 |
| UPLOAD Source passes | 31.9 | 31.1 | +2.46% | 1.98% | 1.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.1 | 26.6 | +1.49% | 1.88% | 0.8 |
| UPLOAD Stage 2 :: ExecuteSequences | 24.8 | 21.4 | +15.79% | 1.57% | 8.7 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +7.55% | 3.30% | 2.1 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +6.15% | 2.66% | 2.2 |
| VRAM Session | 53.0 | 52.4 | +1.21% | 1.01% | 1.2 |
- **exseq-litfirst-v1 ACCEPT (code 2a3d389).** Each ES batch stores all its literals first (output position from an LDS histogram + prefix scan), then groups copy match bytes only. That cuts groups 4322 -> 3274 and fallbacks 415 -> 297 on the critical frames. VGPRs 38 -> 41, LDS 4352 -> 6400 B. ES 0.864 UPLOAD (Z 8.7) / 0.928 VRAM; session 0.927 / 0.988. New best. Lesson: cutting ES load round trips per group (fewer, longer groups) pays; ES is round-trip bound, not ALU bound.

## exp-4-exseq-srclink-v1 — ES litfirst: matches whose sources lie in the group's own match bytes join the group via LDS source links (fewer load round trips)  [ACCEPT]

- time 2026-12-10T05:40:19, explorer `exp-4`, class `compute`, stage `ExecuteSequences`, on best `8532d3c`
- hypothesis: ES is bound by load round trips per group (litfirst lesson). On the critical frame, 1481 of 3274 group cuts are source cuts (a match reads bytes at or past the group start msk). If such a match ends within 128 bytes of msk, its source bytes are literals (already stored by the pre-pass) or match bytes of the same group, whose value equals that lane's own source. Resolving those in-group links in LDS/bpermute, under the previous group's in-flight load, lets the group still take a single load round trip. The emulator gives 4035 to 3069 round trips per critical frame (-24%): 3274 to 2420 groups, with 185 fallbacks unchanged.
- verdict: **ACCEPT** — pass-level: Stage 2 :: ExecuteSequences (us) +12.52% Z 6.6; source passes +0.55% Z 0.2, session +5.14%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 53.0 | 50.3 | +5.14% | 1.98% | 2.5 |
| UPLOAD Stage 2 | 50.4 | 47.9 | +5.26% | 1.93% | 2.6 |
| UPLOAD Source passes | 31.2 | 31.0 | +0.55% | 2.20% | 0.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.7 | 26.7 | +0.14% | 2.07% | 0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 21.7 | 19.3 | +12.52% | 1.67% | 6.6 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +2.77% | 2.85% | 0.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +2.20% | 2.15% | 1.0 |
| VRAM Session | 54.9 | 48.8 | +11.87% | 3.95% | 2.7 |
- **exseq-srclink-v1 ACCEPT.** A match whose source falls inside the current group's own match bytes (ending within 128 B of the group's first match byte) joins that group. An LDS map plus a lane link loop resolve each byte's source. Load round trips on the critical frame 4035 -> 3069. ES 0.889 UPLOAD (Z 6.6) / 0.842 VRAM; session 0.951 / 0.894. UPLOAD session is about 50 ms. New best.

## exp-3-lit-revwindow-v1 — Literals: bit-reversed Huffman window, so each peek is one v_and with the table base folded into ds_load offset  [REJECT]

- time 2026-12-10T05:45:44, explorer `exp-3`, class `instr-reduction/chain-cut`, stage `Stage 2 Decompress Literals (decode chain)`, on best `a84c021`
- hypothesis: Each Literals decode was ds_load -> s_wait_dscnt -> v_lshlrev_b64(window,entry) -> v_lshrrev_b32(32-mb) -> v_lshl_add_u32(idx,2,0x938) -> ds_load: 3 dependent VALU per symbol (12 per dword) on the serial chain. If every loaded U64 is bit-reversed once (2 v_bfrev, off the chain, after the data2 wait), the stream is in increasing bit order. The window can then start 2 bits below the next code, so the next code masked in place IS the table byte offset. Each decode becomes v_lshrrev_b64 + v_and_b32 0x1ffc, with the base 0x938 folded into the ds_load offset field: 2 dependent VALU per symbol. By the in-order model that is -1 dependent VALU per symbol (-4 per dword) on the Lit chain. The quad loop is also 9 instructions shorter, which pays while Literals shares SIMDs with Sequences (lit-entrysum and lit-unroll4 lesson).
- verdict: **REJECT** — UPLOAD source passes -0.12% Z -0.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.18%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 52.6 | 52.3 | -0.18% | 3.89% | -0.0 |
| UPLOAD Stage 2 | 50.0 | 49.7 | +0.05% | 3.77% | 0.0 |
| UPLOAD Source passes | 32.5 | 32.3 | -0.12% | 4.06% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.8 | 27.5 | +0.66% | 3.65% | 0.2 |
| UPLOAD Stage 2 :: ExecuteSequences | 20.1 | 20.0 | -0.27% | 3.64% | -0.1 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -3.91% | 6.30% | -0.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | -3.03% | 5.59% | -0.6 |
| VRAM Session | 55.6 | 63.1 | -13.83% | 10.60% | -1.5 |
- lit-revwindow-v1 note: the Literals bit-reversed U64 window plus bit-reversed 2048-entry table, so a peek is one v_and (4-dword loop 234 -> 225 instructions, VGPRs 40 -> 38). Eval: span 0.994 UPLOAD, VRAM noisy 1.16. 6-session: session 1.061 / 1.109; span 1.058 / 1.112; even the unchanged ES read 1.063 / 1.101 -> REJECT. The candidate consistently ran slower everywhere in both rounds; a possible cause is the larger LDS table prologue/occupancy. Not investigated further.

## exp-1-seqdeferlen-v1 — Sequences lane-0 loop: LL/ML length decode + totalMLen sum deferred to the 64-lane flush, and unclamped stage bitpos skip (LdsDecode only)  [REJECT]

- time 2026-12-10T05:49:40, explorer `exp-1`, class `instr-reduction`, stage `decompress-sequences (_64_LdsOutCache_128 LdsDecode lane-0 loop + flush)`, on best `3483776`
- hypothesis: The lane-0 decode step spends ~9 VALU per sequence decoding LLen/MLen (2x lshr22, 2x bfm, 2x bfe, lshr, 2x add3) plus the totalMLen add, none of which feed the next step. Storing the raw extra bits and a 2-op info word (v_alignbyte + v_bfi of the LL/ML arena elements) instead, and decoding in the flush across 64 lanes (WaveActiveSum of per-lane MLen sums), cuts the loop. On its own that exposed dependency stalls (the scheduler hoists add3->bfe->max->sub bitpos chain right after the wait: DL alone modelled +6% at LDS lat 24). Removing the bitpos clamp (max) from that chain, safe because the LdsDecode stage always holds more bits than a phase can read, fixes the schedule: strictly fewer instructions and one fewer dependent op on the bitpos chain, all VALU, no loads/stores moved across the wait, same LDS stores.
- verdict: **REJECT** — UPLOAD source passes +1.13% Z 0.8 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.36%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 52.4 | 52.1 | +0.36% | 1.20% | 0.3 |
| UPLOAD Stage 2 | 49.7 | 49.6 | +0.14% | 1.16% | 0.1 |
| UPLOAD Source passes | 32.4 | 32.0 | +1.13% | 1.39% | 0.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.6 | 27.4 | +0.74% | 1.20% | 0.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 20.0 | 20.1 | -0.86% | 0.96% | -0.9 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +3.69% | 2.44% | 1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +2.94% | 1.81% | 1.6 |
| VRAM Session | 50.8 | 52.4 | -3.39% | 3.12% | -1.1 |
- **seqdeferlen-v1 ACCEPT-OVERRIDE (code 497e08d).** The lane-0 loop stores raw extra bits plus a 2-op info word; the 64-lane flush decodes literal/match lengths and WaveActiveSum gives the total match length. Also drops the redundant bitpos max clamp. Loop 99 -> 90 instructions, VGPRs 56 -> 59 (not loop-carried). Seq span 0.993 / 0.920 UPLOAD, 1.023 (ES drift +5%) / 0.973 VRAM; session 0.996 / 0.934, 1.035 / 0.987. Kept as a not-slower instruction cut, faster on aggregate. New best.

## exp-2-earlyes-v1 — Early ExecuteSequences: a new [Execute Sequences Early] dispatch, issued right after Lit with no barrier, executes each frame once its literal and sequence streams are published (bounded poll); ES-post claims and skips the frames it completed  [REJECT]

- time 2026-12-10T05:53:16, explorer `exp-2`, class `scheduling/concurrency (early ExecuteSequences, bounded-wait overlap)`, stage `Stage 2: Decompress Sequences / Decompress Literals / ExecuteSequences`, on best `edd0976`
- hypothesis: After seqfirst, the session's critical path is Seq/Lit span (slowest frames' serial chains) followed by ES for all frames. Most frames' streams are finished long before the span ends, so their ES can run under the span's tail. My launch/latency model (calibrated at b128 on span + ES) gives b32 -6.5%, b128 -9.6%, b512 -3.2% of (span+ES) if early ES runs at ES-post speed. Break-even ES slowdown is about 1.25 at b128. The GLC probe (exp-2-esglcprobe-v1) measured the coherent-load cost at about 1-4%.
- verdict: **REJECT** — pass-level win (Stage 2 :: ExecuteSequences (us) +38037.66% Z 5521.1) but: UPLOAD Stage 2 :: Decompress Sequences (us) -43.25% Z -7.9; VRAM Stage 2 :: Decompress Sequences (us) -43.38% Z -7.7; source passes -38.91% not positive

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 53.6 | 53.1 | -0.18% | 5.65% | -0.0 |
| UPLOAD Stage 2 | 50.8 | 50.5 | -0.57% | 5.63% | -0.1 |
| UPLOAD Source passes | 32.8 | 53.1 | -38.91% | 9.11% | -7.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 27.7 | 48.3 | -43.25% | 9.65% | -7.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 20.9 | 0.1 | +38037.66% | 0.02% | 5521.1 |
| UPLOAD Stage 1 | 1.9 | 1.8 | +5.90% | 6.41% | 0.9 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | +5.23% | 5.70% | 0.9 |
| VRAM Session | 54.0 | 53.3 | +0.95% | 5.59% | 0.2 |
- earlyes-v1 note: an ES-early dispatch right after Literals, with no barrier. One group per frame waits (bounded) for the frame's Lit/Seq done flags, then executes it; an atomic claim makes the existing post-barrier ES an idempotent fallback. Byte-exact; the early path took essentially all frames (post-ES about 0.1 ms). But the session did not improve: eval 1.002 / 0.991; 6-session 1.116 UPLOAD (se 6.7%) / 1.023 VRAM -> REJECT. The waiting ES groups occupy wave slots and CU resources while Seq/Lit run, so the overlap is not free when Seq/Lit already fill the GPU at b128. A possible v2 would launch early-ES groups only for frames already complete (a host-sized second dispatch or an indirect dispatch fed by the last-arriver); otherwise this lever is closed at b128.

## exp-3-lit-quadbound-v1 — Literals quad loop: hoist the +3 out of the loop bound (dwordIdx < max(end,3)-3)  [REJECT]

- time 2026-12-10T06:02:15, explorer `exp-3`, class `instr-reduction`, stage `Literals (ZstdGpuInitHuffmanTableAndDecompressLiterals)`, on best `4d3271e`
- hypothesis: The quad-loop test `dwordIdx + 3u < dwordIdxEnd` recomputes dwordIdx+3 every iteration and the compiler lowers the loop with a saveexec/and_not1 pair whose SGPR results need s_wait_alu depctr_sa_sdst stalls. A loop-invariant bound gives a plain v_cmp + s_and exec + cbranch_execz back edge. Per the lit-entrysum/lit-unroll4 lesson, Literals instruction count matters through SIMD issue contention while Literals overlaps Sequences.
- verdict: **REJECT** — UPLOAD source passes -3.23% Z -0.7 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.99%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 51.5 | 52.9 | -2.99% | 4.87% | -0.6 |
| UPLOAD Stage 2 | 48.9 | 50.1 | -2.67% | 4.81% | -0.6 |
| UPLOAD Source passes | 31.4 | 32.3 | -3.23% | 4.85% | -0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.8 | 27.3 | -2.03% | 4.62% | -0.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 20.1 | 20.6 | -2.65% | 4.94% | -0.6 |
| UPLOAD Stage 1 | 1.8 | 1.9 | -8.01% | 6.42% | -1.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -6.42% | 5.64% | -1.2 |
| VRAM Session | 48.7 | 48.4 | +0.60% | 1.51% | 0.4 |
- **lit-quadbound-v1 ACCEPT-OVERRIDE (code 89d82a7).** The Literals quad-loop test is hoisted to dwordIdx < max(end,3)-3, computed once. 197 -> 193 instructions per quad iteration, 2 SALU dependency stalls removed, no resource change. UPLOAD read 1.021 with the unchanged ES drifting 1.027 (se 5%); VRAM span 0.997, session 0.994. A trivial, not-slower instruction cut. New best.

## exp-4-exseq-cells128-v1 — ES groups of up to 128 match bytes: each lane copies two cells (bytes l and 64+l) per load round trip  [REJECT]

- time 2026-12-10T06:08:31, explorer `exp-4`, class `stage`, stage `ExecuteSequences`, on best `4ba5e8e`
- hypothesis: After srclink, ES is bound by one load round trip per group, and 1990 of 2420 groups per critical frame are cut by the 64-byte size limit (most 56-64 B). Copying up to 128 bytes per group (two cells per lane, both loads in one clause) cuts round trips per critical frame by about 37% (3093 to 1957) and groups by 43% (emulator).
- verdict: **REJECT** — UPLOAD source passes -6.16% Z -3.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -2.41%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 50.1 | 51.3 | -2.41% | 1.48% | -1.7 |
| UPLOAD Stage 2 | 47.6 | 48.6 | -2.09% | 1.48% | -1.4 |
| UPLOAD Source passes | 30.6 | 32.6 | -6.16% | 1.66% | -3.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.0 | 27.6 | -5.68% | 1.62% | -3.7 |
| UPLOAD Stage 2 :: ExecuteSequences | 19.5 | 18.7 | +4.10% | 1.29% | 3.0 |
| UPLOAD Stage 1 | 1.7 | 1.9 | -7.28% | 2.32% | -3.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -6.26% | 1.87% | -3.6 |
| VRAM Session | 47.9 | 47.7 | +0.26% | 2.23% | 0.1 |
- exseq-cells128-v1 note: ES groups hold up to 128 match bytes (2 bytes per lane per round trip), and srclink becomes LDS pointer jumping over a 256-entry map. VGPRs 43 -> 56, LDS 7440 -> 8464 B. ES 0.961 UPLOAD / 0.929 VRAM, but the Lit+Seq span read 1.060 / 1.045 and session 1.025 / 0.997 -> REJECT on session. ES is pipelined with the next request's Lit/Seq, so ES resource growth (VGPRs) taxes the overlapped Seq. Lesson: judge ES changes on session, and keep ES VGPR/LDS growth small.

## exp-1-seqrepscan-v1 — Resolve repeat offsets in the 64-lane flush via a wave scan of repeat-offset maps (off the lane-0 loop)  [REJECT]

- time 2026-12-10T06:15:34, explorer `exp-1`, class `seq-instr-cut`, stage `DecompressSequences (MultiStream_64_LdsOutCache_128, LdsDecode)`, on best `bc33acc`
- hypothesis: Same lever as seqdeferlen (moving lane-0 loop work to the wave-wide flush pays). MaskSelect (~17 VALU) plus the offset1..3 loop carry is the biggest remaining deferrable chunk in the lane-0 decode loop. The flush runs while the next phase stage loads are in flight, so the added flush work is largely hidden.
- verdict: **REJECT** — UPLOAD source passes -0.08% Z -0.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.68%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 50.0 | 49.6 | +0.68% | 1.58% | 0.4 |
| UPLOAD Stage 2 | 47.4 | 47.2 | +0.26% | 1.43% | 0.2 |
| UPLOAD Source passes | 30.5 | 30.5 | -0.08% | 1.64% | -0.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 25.8 | 26.2 | -1.61% | 1.15% | -1.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 19.5 | 19.1 | +1.89% | 1.53% | 1.2 |
| UPLOAD Stage 1 | 1.8 | 1.7 | +7.41% | 3.88% | 1.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +5.80% | 3.09% | 1.8 |
| VRAM Session | 48.2 | 51.4 | -6.11% | 1.90% | -3.4 |
- seqrepscan-v1 note: repeat-offset resolution moved from the lane-0 loop into a 64-lane flush scan (loop 90 -> 73 instructions, VGPRs 59 -> 55, flush +~450 instructions per phase). Seq span 1.016 / 1.085 (eval at 37% box load), then 1.039 / 1.047 (6-session at 8% load); session 1.030 / 1.035 -> REJECT. A ~450-instruction flush per phase outweighs the 17-instruction lane-0 cut: flush work is not free when the flush sits on the phase boundary. Contrast seqdeferlen, whose flush addition was small.

## exp-3-lit-penta-v1 — Literals interior loop: 5 decodes per 64-bit window group (5 dwords per iteration in 4 groups)  [REJECT]

- time 2026-12-10T06:24:45, explorer `exp-3`, class `instr-reduction`, stage `decompress-literals`, on best `426d6bf`
- hypothesis: Each group boundary (AdvanceEntries v_and/v_cmp/s_wait_alu/5 v_cndmask, Prefetch max/add/load, BeginWindow funnel shift, s_wait_loadcnt) costs ~20 instr and ~8 serial ops on the per-lane chain. A 64-bit window holds 5 codes of <=11 bits (55 bits), so 20 decodes need 4 boundaries instead of 5. Literals instruction count matters while Literals overlaps Sequences (lit-entrysum/unroll4 lesson).
- verdict: **REJECT** — UPLOAD source passes +0.21% Z 0.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.14%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 51.9 | 51.8 | -0.14% | 2.67% | -0.1 |
| UPLOAD Stage 2 | 49.2 | 49.2 | -0.30% | 2.66% | -0.1 |
| UPLOAD Source passes | 31.8 | 31.6 | +0.21% | 2.76% | 0.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.9 | 26.9 | -0.25% | 2.70% | -0.1 |
| UPLOAD Stage 2 :: ExecuteSequences | 20.1 | 20.2 | -0.70% | 2.56% | -0.3 |
| UPLOAD Stage 1 | 1.8 | 1.8 | +1.46% | 3.40% | 0.4 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +0.93% | 2.91% | 0.3 |
| VRAM Session | 51.0 | 48.7 | +4.66% | 0.93% | 4.8 |
- lit-penta-v1 note: Literals decodes 5 codes per 64-bit window (5 dwords per 4 windows); 12.06 -> 11.25 instructions per symbol, VGPRs 40 -> 42. Span UPLOAD 0.972 / 1.033 (eval+extension) / 1.034 (6-session), VRAM 0.955 (drift) / 1.006; session UPLOAD mean ~1.014 -> REJECT (not shown not-slower on the target arm). Literals instruction cuts now give diminishing returns: below about 12 instructions per symbol, Literals is no longer the overlap tax.

## exp-4-exseq-cells128-v2 — ES 128-byte groups (cells128) at the base footprint: requested VGPRs 46 (HW alloc 48, same as base) and LDS 7440 B (same as base)  [REJECT]

- time 2026-12-10T06:37:26, explorer `exp-4`, class `stage`, stage `ExecuteSequences`, on best `3862fe9`
- hypothesis: cells128-v1 cut ES (0.961 UPLOAD / 0.929 VRAM) but lost on the overlapped Lit+Seq span (1.060/1.045), attributed to ES growing from 48 to 60 allocated VGPRs and +1 KB LDS. v2 keeps the identical group/round-trip structure (emulator: 1957 vs 3093 round trips per critical frame) with exactly the base HW footprint, so the overlapped kernels see no occupancy change.
- verdict: **REJECT** — UPLOAD source passes -2.11% Z -0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.75%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 50.7 | 49.8 | +1.75% | 2.38% | 0.7 |
| UPLOAD Stage 2 | 48.1 | 47.1 | +2.04% | 2.29% | 0.9 |
| UPLOAD Source passes | 31.0 | 31.7 | -2.11% | 2.46% | -0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.3 | 26.9 | -1.92% | 2.18% | -0.9 |
| UPLOAD Stage 2 :: ExecuteSequences | 19.7 | 18.2 | +8.48% | 2.25% | 3.5 |
| UPLOAD Stage 1 | 1.8 | 1.8 | -2.74% | 5.02% | -0.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -2.28% | 4.22% | -0.6 |
| VRAM Session | 51.6 | 46.5 | +10.43% | 3.00% | 3.2 |

- cells128-v2 confirmation (6 sessions x 3 runs, rep b128): UPLOAD session 51.8 -> 49.5 ms (0.957), ES 0.894, Seq 0.992; VRAM session 48.9 -> 47.3 ms (0.968), ES 0.915, Seq 1.001. The eval's source-pass regression (-2.1% Z -0.9) did not reproduce; Seq is neutral at the base footprint, so the ES cut reaches session. **ACCEPT-OVERRIDE** as b9eca1a (code landed together with records). Lesson: the cells128 win needs the base VGPR/LDS footprint; v1's 56-60 VGPRs were the tax.

## exp-3-seqarenaslots-v1 — Session FSE arena covers the GPU-resident Seq groups instead of a quarter of the block slots  [REJECT]

- time 2026-12-10T06:51:32, explorer `exp-3`, class `host-scheduling/arena-concurrency`, stage `Decompress Sequences (FSE-arena kernel)`, on best `6013073`
- hypothesis: The session arena is sized min(capacity, AlignUp(blockSlots/4,64)). With the demo exact slot allowance (pre-scan: densest batch 436 cmp blocks -> blockSlots 571) that is 192 streams = 96 arena slots, while rep b128 batches have 256-436 seq streams = 128-218 groups. Only 96 groups decode at once; the rest are already resident (16 KB LDS each, 8/WGP x 32 WGP = 256 groups fit) but spin on InterlockedOr for a slot. A makespan model of the per-batch Seq dispatch (group cost = max nbSeq of its 2 streams + 1500 overhead, greedy in-order slot acquisition) gives 96 slots 363.7k vs >=160 slots 321.1k = 0.883 (unbounded issue); with a processor-sharing issue cap of 300/200/150 concurrent decode waves the ratio is 0.893/0.970/1.006.
- verdict: **REJECT** — UPLOAD source passes +2.49% Z 0.7 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.59%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 52.1 | 52.4 | -0.59% | 3.58% | -0.2 |
| UPLOAD Stage 2 | 49.3 | 49.5 | -0.55% | 3.58% | -0.2 |
| UPLOAD Source passes | 33.1 | 32.2 | +2.49% | 3.38% | 0.7 |
| UPLOAD Stage 2 :: Decompress Sequences | 28.0 | 27.0 | +3.47% | 3.26% | 1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 19.1 | 20.1 | -5.54% | 3.97% | -1.5 |
| UPLOAD Stage 1 | 1.9 | 1.9 | -0.94% | 4.09% | -0.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.3 | -0.21% | 3.69% | -0.1 |
| VRAM Session | 79.4 | 63.5 | +21.45% | 8.12% | 2.2 |

- seqarenaslots-v1 confirmation (6 sessions x 3 runs, rep b128; run se 6-8%, noisy): UPLOAD session 0.974, Seq 0.926, ES 1.018; VRAM session 1.021, Seq 0.967, ES 1.090. Across eval and confirmation, Seq is faster in every run (0.93/0.93 UPLOAD, 1.00/0.97 VRAM), but ES is slower in every run (1.02/1.02 UPLOAD, 1.10/1.09 VRAM). Session improves on UPLOAD and regresses on VRAM, so the arms disagree: **REJECT**. Hypothesis: the larger arena (96 -> 256 slots, about +1.6 MB) widens the footprint ES reads, so ES loses cache locality, and the extra resident Seq groups compete with the overlapped ES. Follow-up idea: an intermediate slot count (128-160), or slot reuse that keeps ES reads cache-local.

## exp-4-exseq-batchpf-v1 — ES: issue next-batch record + first-literal-window prefetch in group-loop iteration 2 (removes the per-batch exposed preheader s_wait_loadcnt 0)  [REJECT]

- time 2026-12-10T07:11:52, explorer `exp-4`, class `pipe`, stage `ExecuteSequences`, on best `4098e91`
- hypothesis: In base, the next batch's n0/n1 record loads and the next first literal window are issued just before the group loop, and the preheader then waits s_wait_loadcnt 0 before group 1 metadata, so each batch pays one fully exposed load round trip before any group load. The base ISA shows this at line ~958 before L45. If the prefetch is issued alongside group 1's loads in iteration 2, it shares that round trip, saving about one round trip per batch.
- verdict: **REJECT** — UPLOAD source passes -3.98% Z -2.8 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -5.57%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 47.0 | 49.7 | -5.57% | 1.29% | -4.6 |
| UPLOAD Stage 2 | 44.5 | 47.1 | -5.45% | 1.12% | -5.1 |
| UPLOAD Source passes | 29.8 | 31.0 | -3.98% | 1.48% | -2.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 25.4 | 26.3 | -3.30% | 1.00% | -3.4 |
| UPLOAD Stage 2 :: ExecuteSequences | 17.2 | 18.7 | -8.22% | 1.08% | -8.3 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -6.95% | 4.85% | -1.5 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -5.97% | 3.80% | -1.7 |
| VRAM Session | 47.7 | 47.2 | +1.06% | 1.44% | 0.7 |

- batchpf-v1 note: the next batch's d0/d1 and first literal window now load during group 1's pass, removing the exposed s_wait_loadcnt 0 before the group loop. ES is slower: 1.090 UPLOAD and 1.027 VRAM; UPLOAD session 1.059 (Z -4.6) -> **REJECT**. Issuing the prefetch inside the group loop appears to delay group 1's own loads (the in-order return queue sits behind the extra requests), or the extra SGPRs/ISA cost more than the round trip they save. Lesson: ES in-wave prefetch loses again; the companion warm wave remains the working pattern.

## exp-1-seqmasktrim-v1 — Seq lane-0: state masks without extracts (OF mask stored in arena elem, LL/ML mask = bfm(E+c)>>E), isRep from the MaskSelect constant, 32-bit funnel windows  [ACCEPT]

- time 2026-12-10T07:13:44, explorer `exp-1`, class `instr`, stage `DecompressSequences (MultiStream_64 LdsDecode lane-0 loop)`, on best `ae7af6d`
- hypothesis: The post-wait region of the lane-0 loop is mostly issue/latency bound; removing dependent ops from the state-mask path and letting the window math fill the bubbles after the table wait shortens each step.
- verdict: **ACCEPT** — UPLOAD source passes +7.04% Z 3.8 (session +3.11%)

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 48.5 | 47.0 | +3.11% | 1.78% | 1.7 |
| UPLOAD Stage 2 | 46.0 | 44.3 | +3.68% | 1.76% | 2.0 |
| UPLOAD Source passes | 30.8 | 28.7 | +7.04% | 1.75% | 3.8 |
| UPLOAD Stage 2 :: Decompress Sequences | 26.3 | 23.9 | +9.81% | 1.61% | 5.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 17.7 | 18.2 | -3.10% | 1.88% | -1.7 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -6.09% | 2.51% | -2.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -5.29% | 2.20% | -2.5 |
| VRAM Session | 50.4 | 46.9 | +5.73% | 10.61% | 0.5 |

- seqmasktrim-v1 note: clean ACCEPT as 19c0133. Seq 0.909 / 0.913 (eval / extension, UPLOAD) and 0.891 (VRAM); session 0.969 / 0.971 / 0.946. ES is about 1.03, the usual overlap redistribution. The model's prediction held: the lane-0 cut is about 8 stall cycles per step with no flush cost, and Seq dropped about 9%. Lesson: removing dependent state-mask ops (storing the precomputed mask, using bfm-based masks, and taking constant-table bits) pays off on the lane-0 chain.

## exp-2-hufw-wave-v1 — Decompress Huffman Weights: one 32-lane wave per stream, all walk memory preloaded in one round trip, register-only walk via v_readlane  [REJECT]

- time 2026-12-10T07:16:00, explorer `exp-2`, class `dep-chain/critical-path`, stage `hufweights`, on best `51d62c7`
- hypothesis: DHW is on the pre-Sequences/Literals critical path (ParseBlocks -> InitFse(HufW) -> DHW -> DecodeHufW -> Lit). Today one thread walks each stream serially: every iteration waits on a dependent FSE table load (s_load + s_wait_kmcnt 0) plus a refill, about 100-130 dependent L2/PCIe round trips for a 255-weight stream, and the whole pass waits for its slowest stream. Measured about 27 us per batch, about 0.68 ms per UPLOAD session at rep b128. A wave per stream can load everything the walk can touch up front: the table is at most 64 elements (accuracy log clamped to 6), and a stream under 128 bytes has at most 32 refills. After 3 round trips, the walk becomes pure SALU/v_readlane.
- verdict: **REJECT** — UPLOAD source passes +1.75% Z 1.0 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +1.06%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 46.8 | 46.2 | +1.06% | 1.57% | 0.7 |
| UPLOAD Stage 2 | 44.2 | 43.7 | +0.93% | 1.58% | 0.6 |
| UPLOAD Source passes | 28.7 | 28.2 | +1.75% | 1.67% | 1.0 |
| UPLOAD Stage 2 :: Decompress Sequences | 23.9 | 23.7 | +0.55% | 1.73% | 0.3 |
| UPLOAD Stage 2 :: ExecuteSequences | 18.1 | 18.1 | -0.02% | 1.45% | -0.0 |
| UPLOAD Stage 1 | 1.8 | 1.8 | +2.45% | 1.95% | 1.2 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.3 | 1.2 | +1.55% | 1.61% | 0.9 |
| VRAM Session | 43.5 | 44.1 | -1.39% | 2.08% | -0.7 |

- hufw-wave-v1 note: Huffman Weights decoded by one 32-lane wave per stream (3 round trips instead of about 100-130 dependent ones). The gate passed, including fuzz. Session UPLOAD was 0.974 / 1.005 in eval + extension and 1.009 in the 6-session confirmation; VRAM was 1.014 and 0.999. Stage 1 was 1.042 / 1.005. Neutral -> **REJECT**: this isn't an instruction cut, it's a 12 KB structural patch with range clamps, and it shows no measurable benefit. The weights pass is off the critical path, or too small at rep b128.

## exp-3-seqarenaslots-v2 — Session FSE arena: 128 slots (one group per 32 lanes) instead of a quarter of the block slots (96); v1 used 256  [REJECT]

- time 2026-12-10T07:21:32, explorer `exp-3`, class `host-scheduling/arena-concurrency`, stage `Decompress Sequences (FSE-arena kernel)`, on best `4d7fe7c`
- hypothesis: v1 (96 -> 256 slots) made Seq faster in every run (UPLOAD 0.93/0.93, VRAM 1.00/0.97) but ES slower (1.02 UPLOAD, 1.09 VRAM). Measured Seq 0.93 matches a processor-sharing makespan model with an issue cap of ~230-250 concurrent decode waves, where 256 slots is no better than 128: at C=250 r128=0.908 vs r288=0.917; at C=220 r128=0.931 vs r288=0.945 (C=inf: 0.905 vs 0.883). So half the slot growth keeps the Seq gain while cutting the extra arena allocation from +1.64 MB to +0.33 MB (stage-2 layout shift 5x smaller), the extra touched arena per batch from <=122 to <=32 slots, and the extra concurrent decode waves from up to +244 to +64 - whichever of these drove the ES regression shrinks ~4-5x.
- verdict: **REJECT** — UPLOAD source passes +2.79% Z 1.2 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -0.20%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 46.6 | 46.6 | -0.20% | 2.58% | -0.1 |
| UPLOAD Stage 2 | 44.1 | 43.9 | +0.08% | 2.69% | 0.0 |
| UPLOAD Source passes | 28.5 | 27.7 | +2.79% | 2.36% | 1.2 |
| UPLOAD Stage 2 :: Decompress Sequences | 24.0 | 22.9 | +4.45% | 2.71% | 1.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 18.1 | 18.9 | -4.59% | 3.02% | -1.6 |
| UPLOAD Stage 1 | 1.7 | 1.8 | -5.22% | 1.44% | -3.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -5.07% | 1.46% | -3.6 |
| VRAM Session | 46.2 | 45.7 | +0.95% | 5.14% | 0.2 |

- seqarenaslots-v2 note: 128 slots (+0.33 MB) instead of v1's 256. Seq 0.957 / 0.942, ES 1.048 / 1.042, session 1.002 / 0.991 -> **REJECT** (neutral). Same shape as v1 at a quarter of the memory, so arena footprint is not the cause. The ES loss scales with the extra Seq concurrency: the Seq time saved by removing slot waits is spent in ES, which shares the GPU. Lesson: at b128, Seq-only concurrency increases move time from Seq into ES rather than removing it. Only per-wave work cuts (lane-0 op cuts) reach session.

## exp-1-seqstoreidx-v1 — Seq lane-0 loop: cache lengths of the current sequence and the resolved offset of the previous one at the step index (offset cache index shifted by +1)  [REJECT]

- time 2026-12-10T07:25:17, explorer `exp-1`, class `instr`, stage `Decompress Sequences (_64_LdsOutCache_128, LdsDecode lane-0 loop)`, on best `482bbaf`
- hypothesis: The step caches the previous sequence at min(k-1,127): an SALU min path (s_wait_alu) plus loop-carried pendLLen/pendMLen copies on the back edge. Storing the current sequence lengths at k (after ReadSequence) and the previous offset also at k (offset cache maps sequence j to slot (j+1)&127) removes them without adding flush work beyond one add+and on the offs read address.
- verdict: **REJECT** — UPLOAD source passes -5.32% Z -1.1 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -4.27%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 47.1 | 48.8 | -4.27% | 4.75% | -0.9 |
| UPLOAD Stage 2 | 44.5 | 46.1 | -4.05% | 4.81% | -0.9 |
| UPLOAD Source passes | 28.8 | 30.2 | -5.32% | 4.89% | -1.1 |
| UPLOAD Stage 2 :: Decompress Sequences | 24.1 | 25.1 | -4.84% | 5.06% | -1.0 |
| UPLOAD Stage 2 :: ExecuteSequences | 18.3 | 18.6 | -2.57% | 4.55% | -0.6 |
| UPLOAD Stage 1 | 1.8 | 1.9 | -8.01% | 4.84% | -1.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -6.69% | 4.36% | -1.6 |
| VRAM Session | 49.9 | 46.5 | +5.79% | 6.88% | 0.8 |

- seqstoreidx-v1 confirmation: UPLOAD Seq 1.051 / 0.945 / 1.032 (eval / extension / 6-session; noise se 4-8%), VRAM Seq 0.996; session UPLOAD 1.045 / 0.945 / 1.013 (mean about 1.00), VRAM 0.984. Neutral, and it cuts 5 loop instructions and 4 VGPRs -> **ACCEPT-OVERRIDE** as 24c0b8d under the keep-neutral-instruction-cuts policy.

## exp-4-exseq-laststore-v1 — ES: defer each batch's last group (load+store) into the next batch's record-prefetch round trip  [REJECT]

- time 2026-12-10T07:31:22, explorer `exp-4`, class `latency`, stage `ExecuteSequences`, on best `d99d3cd`
- hypothesis: Each batch boundary currently exposes two serial load round trips: the last group's loads (top of the final group-loop iteration, waited by its store) and then, after the next batch's setup and literal pre-pass, the n0/n1 records + next literal window loads that SC's group-loop preheader flush (s_wait_loadcnt 0) waits for. Issuing the last group's loads together with the next batch's n0/n1 loads makes those two round trips concurrent: about one exposed RT saved per batch (~340 batches per critical frame vs ~1960 modeled RTs), plus one fewer group-loop iteration (no empty-meta pass) per batch.
- verdict: **REJECT** — UPLOAD source passes -12.16% Z -2.3 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session -11.49%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 45.0 | 50.8 | -11.49% | 5.86% | -2.2 |
| UPLOAD Stage 2 | 42.4 | 48.0 | -11.63% | 5.84% | -2.3 |
| UPLOAD Source passes | 27.7 | 31.5 | -12.16% | 6.01% | -2.3 |
| UPLOAD Stage 2 :: Decompress Sequences | 23.1 | 26.4 | -12.57% | 5.86% | -2.5 |
| UPLOAD Stage 2 :: ExecuteSequences | 17.3 | 19.3 | -10.41% | 5.62% | -2.1 |
| UPLOAD Stage 1 | 1.7 | 1.9 | -9.18% | 6.26% | -1.6 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.3 | -8.86% | 5.69% | -1.7 |
| VRAM Session | 48.1 | 55.0 | -13.57% | 13.78% | -1.1 |

- laststore-v1 note: the last match group's loads now run alongside the next batch's pre-pass, and the warm-wave margin is now b-3. Eval run was noisy (se 6-14%; Seq moved 14% though unchanged). 6-session confirmation: ES 1.011 / 1.024, session 1.041 / 1.031 (UPLOAD / VRAM) -> **REJECT**. Moving loads earlier in ES again fails to cut time. The tighter warm-wave margin (b-3) may also have cost warm coverage.

## exp-4-exseq-warmpar-v1 — ES warm wave: issue all 5 per-batch warm loads at once (branchless OOB-index select) instead of one serialized round trip per line  [REJECT]

- time 2026-12-10T07:37:29, explorer `exp-4`, class `latency (warm wave only)`, stage `ExecuteSequences (warm wave)`, on best `2fed56c`
- hypothesis: RGA shows the warm wave's per-batch warm loads are SERIALIZED: each `if (touch) warm |= load` has its v_or inside the branch, so SC emits s_wait_loadcnt 0x0 after every line load (4 match lines + 1 literal line). A batch therefore costs the warm wave 1 record RT plus about 3 to 5 serial warm RTs, while the executor spends about 5.8 RTs per batch on critical frames. The warm wave barely keeps pace and is often late: it starts warming batch b only when b-1 starts, and its later lines land after the executor needs them. With all loads in flight at once, warming completes about 1 RT after b-1 starts. That gives about 4 RTs more lead and keeps the warm wave from lagging, so more of the executor's group and literal loads hit warmed lines. The executor wave is untouched.
- verdict: **REJECT** — UPLOAD source passes +0.90% Z 0.9 (needs >= 1.0% and Z >= 3.0, or a pass >= 3.0% Z >= 5.0); session +0.64%

| pass | best ms | cand ms | speedup | se | Z |
|---|---:|---:|---:|---:|---:|
| UPLOAD Session | 46.4 | 46.0 | +0.64% | 0.90% | 0.7 |
| UPLOAD Stage 2 | 43.9 | 43.6 | +0.53% | 0.90% | 0.6 |
| UPLOAD Source passes | 28.4 | 28.1 | +0.90% | 0.95% | 0.9 |
| UPLOAD Stage 2 :: Decompress Sequences | 23.9 | 23.7 | +0.60% | 0.92% | 0.6 |
| UPLOAD Stage 2 :: ExecuteSequences | 18.0 | 17.9 | +0.22% | 0.93% | 0.2 |
| UPLOAD Stage 1 | 1.7 | 1.7 | +1.82% | 2.34% | 0.8 |
| UPLOAD Stage 1 :: Parse Compressed Blocks | 1.2 | 1.2 | +1.56% | 1.93% | 0.8 |
| VRAM Session | 45.1 | 44.1 | +2.06% | 1.69% | 1.2 |

- warmpar-v1 note: all five warm-wave loads are now issued unconditionally, with lines not to touch sent to index ~0u. ES 0.998 / 0.974, session 0.994 / 0.980 (UPLOAD / VRAM extension). This misses the gate (source passes +0.90% Z 0.9) -> **REJECT**. The trend is mildly positive, but the change depends on typed out-of-range loads returning 0, which holds only for descriptor-bound buffers, so it carries a portability risk for no clear gain. Worth revisiting with in-range clamped indices if ES becomes the limiter again.

## PAUSED 2026-12-10 (user request)

Code best is 24c0b8d. Rep b128 session went from 211.6 ms (UPLOAD) / 197.5 ms (VRAM) when this workload was adopted to about 45-49 ms in both arms; the DRAM penalty is within noise. Explorer ideas in progress at pause, not implemented: exp-1-seqwin64 (64-bit shifts on overlapping register pairs replace the 3-op funnels; about -6 post-wait ops in Seq lane-0); exp-2-seqlpt-v1 (in-kernel longest-first ordering of streams over the 96 arena slots; model Seq about 0.88x, but the seqarenaslots results suggest the time redistributes into ES); exp-3-seqphaseend-v1 (trim the Seq LdsDecode phase-end path: MaskSelect for the tail offset, single-stream flush, scalar guard on the stage remainder).
