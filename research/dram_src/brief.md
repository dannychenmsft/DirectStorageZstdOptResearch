# DRAM-source fetch/prefetch research — seed brief (RX 9070 XT, RDNA4)

## Objective
The compressed source buffer may live in system DRAM: either a CPU-written UPLOAD heap read directly by
the shaders, or a CUSTOM L0 heap. The goal is to minimize or eliminate the cost of that, compared with a
VRAM source. The source is consumed far below PCIe bandwidth and is read linearly, so the cost is fetch
**latency**, not bandwidth.

**Do not reintroduce a VRAM staging copy of the source.** Copying the whole source into a VRAM buffer is
the thing being optimized away, and it would just move the cost. Cache-warming, LDS staging of a small
window, deeper or wider prefetch, and reordering are all fair game.

## Metric (Evaluator only)
- `research/dram_src/tools/ab.py` uses the 8-file insects subset (`data/lat_list.txt`, about 190 MB
  compressed) in batches of 12 frames (latency-sized), session path, `--src-upload`, `--no-stable-pwr`.
- Score = the sum over batches of the per-batch GPU session time. Lower is better.
- Accept when the UPLOAD-source speedup is at least 1.0% with Z ≥ 3 (between-session SE), and the
  VRAM-source guard does not regress by more than 1%.

## Measured penalty at real clocks (UPLOAD vs VRAM, HEAD 462aaa8)

| pass | VRAM ms | UPLOAD ms | delta |
|---|---:|---:|---:|
| Session total | ~736 | ~808 | **+72 ms (+9.8%)** |
| Stage 2 :: Decompress Sequences | 294 | 345 | **+51 ms (+17%)** |
| Stage 2 :: Decompress Literals (Huffman) | 53 | 71 | **+18 ms (+34%)** |
| Stage 1 :: Parse Compressed Blocks | 7.8 | 9.6 | +1.8 |
| Stage 0 :: Parse Frames + Stage 1 :: Parse Frames | 6.2 | 8.6 | +2.4 |
| Stage 2 :: Decompress Huffman Weights | 14.5 | 15.5 | +1.0 |
| Stage 2 :: ExecuteSequences (raw literals from source) | 320 | 322 | ~0 |

- A CUSTOM L0 source costs about the same as UPLOAD (+9.0%).
- At throughput batch sizes (1024 frames) the penalty is about 0, because parallelism hides the latency.
  The penalty exists only when the GPU is latency-bound (small batches).
- Measurement note: `SetStablePowerState(TRUE)` down-clocks RDNA4 and adds ±8% per-process noise, so the
  harness passes `--no-stable-pwr`.

## CORRECTION (Evaluator, after 3 null results): the measured sequences kernel is the FSE-ARENA kernel

Session requests always set `partialFlags` (`zstdgpu.cpp` ~2567), so `zstdgpu_GetBatchFseArenaStreamCapacity`
(~921) is nonzero. **Every session batch therefore runs `DecompressSequences_MultiStream_4_LdsOutCache_32`**
(`zstdgpu_ShaderEntry_DecompressSequences_MultiStream_LdsOutCache`, `zstdgpu_shaders.h` ~4067, with
`kzstdgpu_DecompressSequences_FseArena` = 1). The SingleStream kernel described below runs only on the
whole-buffer path, which the A/B never measures. exp-1, exp-2 and exp-4 edited SingleStream and measured
exactly null for that reason. The exp-1 "L2 does not retain UPLOAD reads" conclusion is VOID.

The arena kernel's structure:
- The group is 128 threads (4 × wave32) with 32 streams per group, so each wave has 8 streams. **One lane
  per stream decodes; lanes 8–31 of every wave sit idle in the decode loop.**
- Prologue: the group claims an arena slot (atomics), then builds the FSE tables cooperatively into the
  VRAM `inoutFseArena`. It then loads `seqRef` and calls `InitWithSegment` and the first `Refill` (source).
- Decode loop, per lane: three FSE table loads `srt.inoutFseArena[state]` (VMEM, VRAM), then
  `zstdgpu_ReadSeqBitsAndDecompress` and `zstdgpu_ReadExtraBitsAndUpdateState`, which refill the
  `Backward_BitBuffer_V0` with 32-bit loads from the source (VMEM). Output goes to an LDS store cache,
  flushed cooperatively every 32 sequences.
- ISA (gfx1201, `tools/isa.ps1`): bitstream and table loads are `global_load_b32`/`buffer_load_b32`, both on
  the **in-order `loadcnt`** counter. A register prefetch older than the next table load is therefore
  drained when that table load is waited. To hide source latency, the prefetched bytes must arrive via a
  path whose wait is not forced by the per-sequence table loads. Options:
  - move the per-sequence table lookups off `loadcnt`, e.g. FSE tables in LDS (`dscnt`);
  - issue the prefetch after the table loads, so it is younger and the wait is `loadcnt(1)`, not 0;
  - stage the bitstream in LDS using the idle lanes or a separate phase;
  - use wider loads (fewer round trips).

## (Superseded for the session path) Where the source is read (AMD PC kernel selection, `zstdgpu.cpp` ~1036)

1. **Decompress Sequences** (WHOLE-BUFFER path only; see the correction above): `DecompressSequences_SingleStream_ScalarFseLoad32`
   (`zstdgpu_ShaderEntry_DecompressSequences_SingleStream`, `zstdgpu_shaders.h` ~3726).
   - One 32-lane group per sequence stream (one per compressed block). **Lane 0 runs the entire FSE
     recurrence serially; lanes 1–31 return immediately.**
   - Source bits come from `zstdgpu_Backward_BitBuffer_V0` (`zstdgpu_structs.h` ~1332–1480).
   - `Refill` does a **demand 32-bit load** (`zstdgpu_ByteOffsetLoadU32`) exactly when `bitcnt < needed`,
     with the result consumed immediately. Every refill is therefore a fully exposed round trip to DRAM.
   - A sequence consumes about 20–60 bits, so there is roughly one dependent DRAM round trip per sequence.
   - Note that `bitbuf` is 64 bits wide but is refilled 32 bits at a time.
   - Helpers: `zstdgpu_ReadSeqBitsAndDecompress` (~3448) and `zstdgpu_ReadExtraBitsAndUpdateState` (~3511).
   - Batches with more CMP blocks than the FSE arena holds use `DecompressSequences_MultiStream_4_LdsOutCache_32`
     (~4100–4360), which uses the same bitbuffer. It is not exercised by the 12-frame batches.
2. **Decompress Literals**: the fused `InitHuffmanTableAndDecompressLiterals` kernel
   (`zstdgpu_DecompressHuffmanCompressedLiterals`, ~3288).
   - One lane per literal stream (4 streams per block), with `kzstdgpu_StreamsPerGroup_DecompressLiterals_AMD`.
   - `zstdgpu_HuffmanStream` (`zstdgpu_structs.h` ~1520) loads aligned U64s backwards with a **one-deep
     prefetch** (`data1`, issued about 4 literals before it is needed). That lead is likely far shorter
     than DRAM latency.
3. **Parse Frames / Parse Compressed Blocks** (~767, ~1390): serial forward header walks
   (`zstdgpu_Forward_BitBuffer`) with dependent loads.
4. **Huffman weights** (~2722, ~2851), **RAW-literal copy** in ExecuteSequences (~4971), and RAW-block memcpy.

## Promising directions (classes)
- `warm`: idle-lane cache warming. Other lanes or waves touch every cache line of the segment up front, in
  parallel, before the serial walker needs it. This turns N serial DRAM round trips into one parallel burst,
  after which the serial loads hit L2/MALL. Loads must not be dead-code-eliminated.
- `stage`: cooperative LDS staging of the segment, or a sliding window of it, by the idle lanes. The
  serial reader then consumes from LDS.
- `deep-prefetch`: the bitbuffer keeps one or more loads in flight ahead of consumption, via a ring of
  prefetched dwords/qwords issued several refills early.
- `wide`: wider loads (U64/U128 `Load2`/`Load4`) so each round trip brings more bits.
- `early-issue`: issue the first source loads before the FSE/Huffman table work so their latency overlaps it.
- `huf-prefetch`: deeper prefetch for the Huffman literal streams.
- `parse`: latency hiding for the frame/block header walks.
- `sched`: reorder or overlap passes so that one pass's source latency hides behind other work.

## Rules for proposals
- Edit only files under `zstd/zstdgpu/`, normally the shaders (`zstdgpu_shaders.h`, `zstdgpu_structs.h`,
  `Shaders/*.hlsl(i)`). Make one focused change per proposal.
- The change must stay byte-exact on every path: UPLOAD, VRAM, and whole-buffer; all vendors' code paths
  must keep compiling; the CPU build of the shader code (`zstdgpu_shaders.h` is also compiled as C++)
  must keep compiling.
- Bounds: never read past the source buffer (`srt.compressedBufferSizeInBytes`) or before byte 0 of a
  segment in a way that could fault. Reads within the buffer but outside the segment are fine if they are
  masked.
