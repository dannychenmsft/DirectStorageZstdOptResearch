/**
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 */

#ifndef ZSTDGPU_EXECUTE_SEQUENCES_H
#define ZSTDGPU_EXECUTE_SEQUENCES_H

// Variant options, set by the shader before including this header:
// - ZSTDGPU_EXECUTE_SEQUENCES_CHUNK_SIZE: the most sequences per chunk; a bound below 128 drops unused dependency mask
//   words.
// - ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS: each lane copies its own matches and the dependency state is packed, which
//   keeps fewer registers live than the wave sharing long matches.
// - ZSTDGPU_EXECUTE_SEQUENCES_BLIND_EDGES: a literal edge word whose other bytes belong to a pending match is written
//   with one exchange instead of a masked merge.

// One wave owns a frame; only the chunk's output starts need LDS for dependency lookup. A one-slot window keeps chunks
// small, which retires dependent matches sooner.
#ifndef ZSTDGPU_EXECUTE_SEQUENCES_SLOTS
#   define ZSTDGPU_EXECUTE_SEQUENCES_SLOTS 1u
#endif
#ifndef ZSTDGPU_EXECUTE_SEQUENCES_CHUNK_SIZE
#   define ZSTDGPU_EXECUTE_SEQUENCES_CHUNK_SIZE 128u
#endif
static const uint32_t kzstdgpu_ExecuteSequences_ChunkSize = ZSTDGPU_EXECUTE_SEQUENCES_CHUNK_SIZE;
static const uint32_t kzstdgpu_ExecuteSequences_LdsSize = kzstdgpu_ExecuteSequences_ChunkSize;
static const uint32_t kzstdgpu_ExecuteSequences_MaxSlots = ZSTDGPU_EXECUTE_SEQUENCES_SLOTS;
static const uint32_t kzstdgpu_ExecuteSequences_CoopMinLen = 128u;
#ifdef ZSTDGPU_EXECUTE_SEQUENCES_BLIND_EDGES
static const bool kzstdgpu_ExecuteSequences_BlindEdges = true;
#else
static const bool kzstdgpu_ExecuteSequences_BlindEdges = false;
#endif

// Only the frame's wave reads its output, so cross-lane reads rely on that wave's memory operations completing in
// program order, as the original executor's match copy does, instead of a UAV fence per retirement round.
#define zstdgpu_ExecuteSequences_OutputBarrier()
#define zstdgpu_ExecuteSequences_OutputLdsBarrier() GroupMemoryBarrier()

static uint32_t zstdgpu_ExecuteSequences_LoadWord(ByteAddressBuffer src, uint32_t pos, uint32_t count = 4u)
{
    const uint32_t shift = (pos & 3u) * 8u;
    const uint32_t a = src.Load(pos & ~3u);
    if (shift == 0u)
        return a;
    if (count <= 4u - (pos & 3u))
        return a >> shift;
    return (a >> shift) | (src.Load((pos & ~3u) + 4u) << (32u - shift));
}

static uint32_t zstdgpu_ExecuteSequences_LoadWord(RWByteAddressBuffer src, uint32_t pos, uint32_t count = 4u)
{
    const uint32_t shift = (pos & 3u) * 8u;
    const uint32_t a = src.Load(pos & ~3u);
    if (shift == 0u)
        return a;
    if (count <= 4u - (pos & 3u))
        return a >> shift;
    return (a >> shift) | (src.Load((pos & ~3u) + 4u) << (32u - shift));
}

static uint32_t4 zstdgpu_ExecuteSequences_LoadWords(ByteAddressBuffer src, uint32_t pos)
{
    const uint32_t shift = (pos & 3u) * 8u;
    const uint32_t4 a = src.Load4(pos & ~3u);
    if (shift == 0u)
        return a;
    const uint32_t b = src.Load((pos & ~3u) + 16u);
    return uint32_t4(
        (a.x >> shift) | (a.y << (32u - shift)),
        (a.y >> shift) | (a.z << (32u - shift)),
        (a.z >> shift) | (a.w << (32u - shift)),
        (a.w >> shift) | (b << (32u - shift)));
}

static uint32_t4 zstdgpu_ExecuteSequences_LoadWords(RWByteAddressBuffer src, uint32_t pos)
{
    const uint32_t shift = (pos & 3u) * 8u;
    const uint32_t4 a = src.Load4(pos & ~3u);
    if (shift == 0u)
        return a;
    const uint32_t b = src.Load((pos & ~3u) + 16u);
    return uint32_t4(
        (a.x >> shift) | (a.y << (32u - shift)),
        (a.y >> shift) | (a.z << (32u - shift)),
        (a.z >> shift) | (a.w << (32u - shift)),
        (a.w >> shift) | (b << (32u - shift)));
}

static uint32_t zstdgpu_ExecuteSequences_ByteMask(uint32_t begin, uint32_t end)
{
    return (~0u >> ((4u - (end - begin)) * 8u)) << (begin * 8u);
}

static void zstdgpu_ExecuteSequences_StoreMasked(RWByteAddressBuffer dst, uint32_t pos, uint32_t value, uint32_t mask)
{
    // Adjacent sequences can own different bytes of the same word.
    uint32_t unused;
    dst.InterlockedAnd(pos, ~mask, unused);
    dst.InterlockedOr(pos, value & mask, unused);
}

static void zstdgpu_ExecuteSequences_StoreEdge(
    RWByteAddressBuffer dst,
    uint32_t pos,
    uint32_t value,
    uint32_t mask,
    bool blind)
{
    // A blind edge's other bytes belong to a pending match, which rewrites them later. One exchange avoids mixing a
    // plain store with the later masked merge on the same word, which is slow on some GPUs.
    uint32_t unused;
    if (blind)
        dst.InterlockedExchange(pos, value, unused);
    else
        zstdgpu_ExecuteSequences_StoreMasked(dst, pos, value, mask);
}

#define ZSTDGPU_EXECUTE_SEQUENCES_COPY(SrcType)                                                                  \
    static void zstdgpu_ExecuteSequences_Copy(                                                                   \
        RWByteAddressBuffer dst,                                                                                 \
        uint32_t dstOfs,                                                                                         \
        SrcType src,                                                                                             \
        uint32_t srcOfs,                                                                                         \
        uint32_t count,                                                                                          \
        bool blindHead = false,                                                                                  \
        bool blindTail = false)                                                                                  \
    {                                                                                                            \
        if (count == 0u)                                                                                         \
            return;                                                                                              \
        const uint32_t end = dstOfs + count;                                                                     \
        uint32_t p = dstOfs;                                                                                     \
        const uint32_t head = p & 3u;                                                                            \
        if (head != 0u)                                                                                          \
        {                                                                                                        \
            const uint32_t word = p - head;                                                                      \
            zstdgpu_ExecuteSequences_StoreEdge(                                                                  \
                dst,                                                                                             \
                word,                                                                                            \
                zstdgpu_ExecuteSequences_LoadWord(src, srcOfs, zstdgpu_MinU32(count, 4u - head)) << (head * 8u), \
                zstdgpu_ExecuteSequences_ByteMask(head, zstdgpu_MinU32(4u, end - word)),                         \
                blindHead && (end - word >= 4u || blindTail));                                                   \
            p = word + 4u;                                                                                       \
        }                                                                                                        \
        ZSTDGPU_LOOP for (; p + 16u <= end; p += 16u)                                                            \
            dst.Store4(p, zstdgpu_ExecuteSequences_LoadWords(src, srcOfs + (p - dstOfs)));                       \
        ZSTDGPU_LOOP for (; p + 4u <= end; p += 4u)                                                              \
            dst.Store(p, zstdgpu_ExecuteSequences_LoadWord(src, srcOfs + (p - dstOfs)));                         \
        if (p < end)                                                                                             \
            zstdgpu_ExecuteSequences_StoreEdge(                                                                  \
                dst,                                                                                             \
                p,                                                                                               \
                zstdgpu_ExecuteSequences_LoadWord(src, srcOfs + (p - dstOfs), end - p),                          \
                zstdgpu_ExecuteSequences_ByteMask(0u, end - p),                                                  \
                blindTail);                                                                                      \
    }

ZSTDGPU_EXECUTE_SEQUENCES_COPY(ByteAddressBuffer)
ZSTDGPU_EXECUTE_SEQUENCES_COPY(RWByteAddressBuffer)
#undef ZSTDGPU_EXECUTE_SEQUENCES_COPY

static void zstdgpu_ExecuteSequences_FillWord(
    RWByteAddressBuffer dst,
    uint32_t dstOfs,
    uint32_t count,
    uint32_t value,
    bool blindHead = false,
    bool blindTail = false)
{
    if (count == 0u)
        return;
    const uint32_t end = dstOfs + count;
    uint32_t p = dstOfs;
    const uint32_t head = p & 3u;
    if (head != 0u)
    {
        const uint32_t word = p - head;
        zstdgpu_ExecuteSequences_StoreEdge(
            dst,
            word,
            value,
            zstdgpu_ExecuteSequences_ByteMask(head, zstdgpu_MinU32(4u, end - word)),
            blindHead && (end - word >= 4u || blindTail));
        p = word + 4u;
    }
    ZSTDGPU_LOOP for (; p + 16u <= end; p += 16u) dst.Store4(p, uint32_t4(value, value, value, value));
    ZSTDGPU_LOOP for (; p + 4u <= end; p += 4u) dst.Store(p, value);
    if (p < end)
        zstdgpu_ExecuteSequences_StoreEdge(dst, p, value, zstdgpu_ExecuteSequences_ByteMask(0u, end - p), blindTail);
}

static void zstdgpu_ExecuteSequences_Fill(
    RWByteAddressBuffer dst,
    uint32_t dstOfs,
    uint32_t count,
    uint32_t symbol,
    bool blindHead = false,
    bool blindTail = false)
{
    zstdgpu_ExecuteSequences_FillWord(dst, dstOfs, count, symbol * 0x01010101u, blindHead, blindTail);
}

static void zstdgpu_ExecuteSequences_EmitPattern(
    RWByteAddressBuffer dst, uint32_t matchDst, uint32_t matchSrc, uint32_t offset, uint32_t begin, uint32_t count)
{
    // Two- and four-byte periods repeat identically in every aligned output word.
    uint32_t value = zstdgpu_ExecuteSequences_LoadWord(dst, matchSrc, offset);
    if (offset == 2u)
        value = (value & 65535u) * 65537u;
    const uint32_t shift = (matchDst & 3u) * 8u;
    if (shift != 0u)
        value = (value << shift) | (value >> (32u - shift));
    zstdgpu_ExecuteSequences_FillWord(dst, matchDst + begin, count, value);
}

static void zstdgpu_ExecuteSequences_Tile(
    RWByteAddressBuffer dst,
    uint32_t matchDst,
    uint32_t matchSrc,
    uint32_t offset,
    uint32_t begin,
    uint32_t count)
{
    const uint32_t stripeDst = matchDst + begin;
    const uint32_t phase = begin % offset;
    const uint32_t seed = zstdgpu_MinU32(offset, count);
    const uint32_t first = zstdgpu_MinU32(offset - phase, seed);
    zstdgpu_ExecuteSequences_Copy(dst, stripeDst, dst, matchSrc + phase, first);
    zstdgpu_ExecuteSequences_Copy(dst, stripeDst + first, dst, matchSrc, seed - first);
    ZSTDGPU_LOOP for (uint32_t filled = seed; filled < count;)
    {
        const uint32_t n = zstdgpu_MinU32(filled, count - filled);
        zstdgpu_ExecuteSequences_Copy(dst, stripeDst + filled, dst, stripeDst, n);
        filled += n;
    }
}

static void zstdgpu_ExecuteSequences_EmitMatch(
    RWByteAddressBuffer dst,
    uint32_t matchDst,
    uint32_t matchSrc,
    uint32_t length,
    uint32_t offset)
{
#ifdef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
    if (offset == 1u || offset == 2u || offset == 4u)
    {
        // A one-, two- or four-byte period repeats identically in every aligned output word.
        uint32_t value = zstdgpu_ExecuteSequences_LoadWord(dst, matchSrc, offset);
        if (offset == 1u)
            value = (value & 255u) * 0x01010101u;
        else if (offset == 2u)
            value = (value & 65535u) * 65537u;
        const uint32_t shift = (matchDst & 3u) * 8u;
        if (shift != 0u)
            value = (value << shift) | (value >> (32u - shift));
        zstdgpu_ExecuteSequences_FillWord(dst, matchDst, length, value);
        return;
    }
    // Each step copies the longest prefix that does not overlap its source, so a non-overlapping match takes one step
    // and an overlapping one doubles its copied prefix per step.
    uint32_t src = matchSrc;
    uint32_t filled = 0u;
    uint32_t n = zstdgpu_MinU32(offset, length);
    ZSTDGPU_LOOP while (filled < length)
    {
        zstdgpu_ExecuteSequences_Copy(dst, matchDst + filled, dst, src, n);
        filled += n;
        src = matchDst;
        n = zstdgpu_MinU32(filled, length - filled);
    }
#else
    if (offset >= length)
        zstdgpu_ExecuteSequences_Copy(dst, matchDst, dst, matchSrc, length);
    else if (offset == 1u)
        zstdgpu_ExecuteSequences_Fill(
            dst,
            matchDst,
            length,
            zstdgpu_ExecuteSequences_LoadWord(dst, matchSrc, 1u) & 255u);
    else if (offset == 2u || offset == 4u)
        zstdgpu_ExecuteSequences_EmitPattern(dst, matchDst, matchSrc, offset, 0u, length);
    else
        zstdgpu_ExecuteSequences_Tile(dst, matchDst, matchSrc, offset, 0u, length);
#endif
}

static uint32_t4 zstdgpu_ExecuteSequences_ChunkBits(uint32_t4 mask)
{
    return uint32_t4(
        mask.x,
        kzstdgpu_ExecuteSequences_ChunkSize > 32u ? mask.y : 0u,
        kzstdgpu_ExecuteSequences_ChunkSize > 64u ? mask.z : 0u,
        kzstdgpu_ExecuteSequences_ChunkSize > 96u ? mask.w : 0u);
}

static uint32_t zstdgpu_ExecuteSequences_RangeWord(uint32_t begin, uint32_t end, uint32_t word)
{
    const uint32_t lo = word * 32u;
    if (lo >= kzstdgpu_ExecuteSequences_ChunkSize || begin > end || end < lo || begin >= lo + 32u)
        return 0u;
    const uint32_t a = begin > lo ? begin - lo : 0u;
    const uint32_t b = zstdgpu_MinU32(end - lo, 31u);
    return (~0u << a) & (~0u >> (31u - b));
}

static uint32_t4 zstdgpu_ExecuteSequences_RangeMask(uint32_t begin, uint32_t end)
{
    return uint32_t4(
        zstdgpu_ExecuteSequences_RangeWord(begin, end, 0u),
        zstdgpu_ExecuteSequences_RangeWord(begin, end, 1u),
        zstdgpu_ExecuteSequences_RangeWord(begin, end, 2u),
        zstdgpu_ExecuteSequences_RangeWord(begin, end, 3u));
}

static uint32_t zstdgpu_ExecuteSequences_SequenceAt(ZSTDGPU_PARAM_LDS_IN(uint32_t) starts, uint32_t pos, uint32_t count)
{
    uint32_t lo = 0u;
    uint32_t hi = count - 1u;
    ZSTDGPU_LOOP while (lo < hi)
    {
        const uint32_t mid = (lo + hi + 1u) >> 1u;
        if (zstdgpu_LdsLoadU32(starts + mid) <= pos)
            lo = mid;
        else
            hi = mid - 1u;
    }
    return lo;
}

static uint32_t zstdgpu_ExecuteSequences_FirstBit(uint32_t4 mask)
{
    if (mask.x != 0u)
        return zstdgpu_FindFirstBitLoU32(mask.x);
    if (mask.y != 0u)
        return 32u + zstdgpu_FindFirstBitLoU32(mask.y);
    if (mask.z != 0u)
        return 64u + zstdgpu_FindFirstBitLoU32(mask.z);
    return 96u + zstdgpu_FindFirstBitLoU32(mask.w);
}

static uint32_t2 zstdgpu_ExecuteSequences_Stripe(uint32_t dstOfs, uint32_t length, uint32_t lane, uint32_t width)
{
    // Word-aligned interior boundaries avoid atomic stores between cooperating lanes.
    const uint32_t head = dstOfs & 3u;
    const uint32_t words = (length + head + 3u) / 4u;
    const uint32_t stripe = ((words + width - 1u) / width) * 4u;
    const uint32_t lo = lane * stripe;
    const uint32_t hi = lo + stripe;
    const uint32_t begin = lo > head ? zstdgpu_MinU32(lo - head, length) : 0u;
    const uint32_t end = hi > head ? zstdgpu_MinU32(hi - head, length) : 0u;
    return uint32_t2(begin, end - begin);
}

static void zstdgpu_ExecuteSequences_Lit(
    ZSTDGPU_PARAM_INOUT(zstdgpu_ExecuteSequences_SRT) srt,
    ByteAddressBuffer literals,
    uint32_t litBufEnd,
    uint32_t litOfs,
    uint32_t litSize,
    bool rle,
    uint32_t symbol,
    uint32_t dstOfs,
    uint32_t dstEnd,
    uint32_t seqIdx,
    uint32_t seqEnd,
    ZSTDGPU_PARAM_LDS_INOUT(uint32_t) starts)
{
    const uint32_t lane = WaveGetLaneIndex();
    const uint32_t width = WaveGetLaneCount();
    const uint32_t chunkSize =
        zstdgpu_MinU32(kzstdgpu_ExecuteSequences_ChunkSize, width * kzstdgpu_ExecuteSequences_MaxSlots);
    const uint32_t slots = chunkSize / width;
    const uint32_t litEnd = litOfs + litSize;

    ZSTDGPU_LOOP for (; seqIdx < seqEnd; seqIdx += chunkSize)
    {
        const uint32_t n = zstdgpu_MinU32(seqEnd - seqIdx, chunkSize);
        const uint32_t chunkBase = dstOfs;
        uint32_t matchDst[kzstdgpu_ExecuteSequences_MaxSlots];
#ifndef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
        uint32_t matchSrc[kzstdgpu_ExecuteSequences_MaxSlots];
#endif
        uint32_t matchLen[kzstdgpu_ExecuteSequences_MaxSlots];
        uint32_t offset[kzstdgpu_ExecuteSequences_MaxSlots];
#ifdef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
        // Each slot's blocking sequence range [k0, k1] packed as `k0 | (k1 << 16)`; its mask is rebuilt per round.
        uint32_t blockers[kzstdgpu_ExecuteSequences_MaxSlots];
#   define zstdgpu_ExecuteSequences_MatchSrc(s) (matchDst[s] - offset[s])
#else
        uint32_t4 blockers[kzstdgpu_ExecuteSequences_MaxSlots];
#   define zstdgpu_ExecuteSequences_MatchSrc(s) matchSrc[s]
#endif

        ZSTDGPU_UNROLL for (uint32_t s = 0u; s < kzstdgpu_ExecuteSequences_MaxSlots; ++s)
        {
            if (s < slots)
            {
                const uint32_t j = s * width + lane;
                const uint32_t idx = zstdgpu_MinU32(seqIdx + j, seqEnd - 1u);
                const uint32_t d0 = srt.inDecompressedLiterals_Seqs[zstdgpu_SeqRecordDword0(srt.ArenaTopDwords, idx)];
                const uint32_t d1 = srt.inDecompressedLiterals_Seqs[zstdgpu_SeqRecordDword1(srt.ArenaTopDwords, idx)];
                const uint32_t ll = j < n ? zstdgpu_SeqUnpackLLen(d0) : 0u;
                const uint32_t ml = j < n ? zstdgpu_SeqUnpackMLen(d0, d1) : 0u;
                const uint32_t outStart = dstOfs + WavePrefixSum(ll + ml);
                const uint32_t litStart = litOfs + WavePrefixSum(ll);
                if (j < n)
                    zstdgpu_LdsStoreU32(starts + j, outStart);
                matchDst[s] = outStart + ll;
                offset[s] = zstdgpu_SeqUnpackOffs(d1);
                // Root views are not bounds-checked: a corrupt offset (zero, or reaching before the output buffer) must
                // not spin in the tiler or read below address zero, so such a match emits nothing.
                const bool validMatch = offset[s] != 0u && offset[s] <= matchDst[s];
                matchLen[s] = validMatch && matchDst[s] < dstEnd ? zstdgpu_MinU32(ml, dstEnd - matchDst[s]) : 0u;
#ifndef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
                matchSrc[s] = matchDst[s] - offset[s];
#endif
                uint32_t count = outStart < dstEnd ? zstdgpu_MinU32(ll, dstEnd - outStart) : 0u;
                if (!rle)
                    count = zstdgpu_MinU32(count, litStart < litBufEnd ? litBufEnd - litStart : 0u);
                // Every match of the chunk is still pending and at least three bytes long, so a literal edge word's
                // other bytes belong to a neighbouring match that rewrites them later. Lane 0's head word can hold
                // final output of the previous chunk.
                const bool blindHead = kzstdgpu_ExecuteSequences_BlindEdges && j != 0u && (outStart & ~3u) >= chunkBase;
                const bool blindTail = kzstdgpu_ExecuteSequences_BlindEdges && matchLen[s] != 0u &&
                                       ((outStart + count + 3u) & ~3u) <= matchDst[s] + matchLen[s];
                if (rle)
                    zstdgpu_ExecuteSequences_Fill(
                        srt.inoutUnCompressedFramesData_Exec, outStart, count, symbol, blindHead, blindTail);
                else
                    zstdgpu_ExecuteSequences_Copy(
                        srt.inoutUnCompressedFramesData_Exec,
                        outStart,
                        literals,
                        litStart,
                        count,
                        blindHead,
                        blindTail);
                dstOfs += WaveActiveSum(ll + ml);
                litOfs += WaveActiveSum(ll);
            }
        }
        zstdgpu_ExecuteSequences_OutputLdsBarrier();

        ZSTDGPU_UNROLL for (uint32_t s = 0u; s < kzstdgpu_ExecuteSequences_MaxSlots; ++s)
        {
            if (s < slots)
            {
                const uint32_t j = s * width + lane;
                const uint32_t matchSrcS = zstdgpu_ExecuteSequences_MatchSrc(s);
                const uint32_t srcEnd = matchSrcS + zstdgpu_MinU32(offset[s], matchLen[s]);
                uint32_t k0 = 1u;
                uint32_t k1 = 0u;
                if (j < n && j != 0u && matchLen[s] != 0u && srcEnd > chunkBase)
                {
                    k0 = matchSrcS <= chunkBase ? 0u : zstdgpu_ExecuteSequences_SequenceAt(starts, matchSrcS, n);
                    k1 = zstdgpu_MinU32(j - 1u, zstdgpu_ExecuteSequences_SequenceAt(starts, srcEnd - 1u, n));
                }
#ifdef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
                blockers[s] = k0 | (k1 << 16u);
#else
                blockers[s] = zstdgpu_ExecuteSequences_RangeMask(k0, k1);
#endif
            }
        }
        uint32_t4 pending = zstdgpu_ExecuteSequences_RangeMask(0u, n - 1u);

        // All literals are final. A ready match reads no pending match range; its
        // period is therefore final too, so ready matches can run concurrently.
        ZSTDGPU_LOOP while ((pending.x | pending.y | pending.z | pending.w) != 0u)
        {
            uint32_t4 retired = uint32_t4(0u, 0u, 0u, 0u);
            ZSTDGPU_UNROLL for (uint32_t s = 0u; s < kzstdgpu_ExecuteSequences_MaxSlots; ++s)
            {
                if (s < slots)
                {
                    const uint32_t j = s * width + lane;
                    const uint32_t word = j < 32u ? pending.x : j < 64u ? pending.y : j < 96u ? pending.z : pending.w;
#ifdef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
                    const uint32_t4 blockMask =
                        zstdgpu_ExecuteSequences_RangeMask(blockers[s] & 65535u, blockers[s] >> 16u);
#else
                    const uint32_t4 blockMask = blockers[s];
#endif
                    const uint32_t blocked = (pending.x & blockMask.x) | (pending.y & blockMask.y) |
                                             (pending.z & blockMask.z) | (pending.w & blockMask.w);
                    const bool ready = ((word >> (j & 31u)) & 1u) != 0u && blocked == 0u;
                    const uint32_t4 done = zstdgpu_ExecuteSequences_ChunkBits(WaveActiveBallot(ready));
                    if (width < 32u)
                    {
                        const uint32_t base = s * width;
                        const uint32_t bits = done.x << (base & 31u);
                        if (base < 32u)
                            retired.x |= bits;
                        else if (base < 64u)
                            retired.y |= bits;
                        else if (base < 96u)
                            retired.z |= bits;
                        else
                            retired.w |= bits;
                    }
                    else if (width == 32u)
                    {
                        if (s == 0u)
                            retired.x = done.x;
                        if (s == 1u)
                            retired.y = done.x;
                        if (s == 2u)
                            retired.z = done.x;
                        if (s == 3u)
                            retired.w = done.x;
                    }
                    else if (width == 64u)
                    {
                        if (s == 0u)
                        {
                            retired.x = done.x;
                            retired.y = done.y;
                        }
                        else
                        {
                            retired.z = done.x;
                            retired.w = done.y;
                        }
                    }
                    else
                        retired = done;

#ifdef ZSTDGPU_EXECUTE_SEQUENCES_LOW_REGISTERS
                    if (ready)
                        zstdgpu_ExecuteSequences_EmitMatch(
                            srt.inoutUnCompressedFramesData_Exec,
                            matchDst[s],
                            zstdgpu_ExecuteSequences_MatchSrc(s),
                            matchLen[s],
                            offset[s]);
#else
                    const bool coop = ready && matchLen[s] >= kzstdgpu_ExecuteSequences_CoopMinLen;
                    if (ready && !coop)
                        zstdgpu_ExecuteSequences_EmitMatch(
                            srt.inoutUnCompressedFramesData_Exec,
                            matchDst[s],
                            matchSrc[s],
                            matchLen[s],
                            offset[s]);
                    uint32_t4 longMatches = WaveActiveBallot(coop);
                    ZSTDGPU_LOOP while ((longMatches.x | longMatches.y | longMatches.z | longMatches.w) != 0u)
                    {
                        const uint32_t owner = zstdgpu_ExecuteSequences_FirstBit(longMatches);
                        const uint32_t md = WaveReadLaneAt(matchDst[s], owner);
                        const uint32_t ms = WaveReadLaneAt(matchSrc[s], owner);
                        const uint32_t ml = WaveReadLaneAt(matchLen[s], owner);
                        const uint32_t off = WaveReadLaneAt(offset[s], owner);
                        const uint32_t2 stripe = zstdgpu_ExecuteSequences_Stripe(md, ml, lane, width);
                        const uint32_t begin = stripe.x;
                        const uint32_t count = stripe.y;
                        if (off == 1u)
                            zstdgpu_ExecuteSequences_Fill(
                                srt.inoutUnCompressedFramesData_Exec,
                                md + begin,
                                count,
                                zstdgpu_ExecuteSequences_LoadWord(srt.inoutUnCompressedFramesData_Exec, ms, 1u) & 255u);
                        else if (off == 2u || off == 4u)
                            zstdgpu_ExecuteSequences_EmitPattern(
                                srt.inoutUnCompressedFramesData_Exec, md, ms, off, begin, count);
                        else if (off >= ml)
                            zstdgpu_ExecuteSequences_Copy(
                                srt.inoutUnCompressedFramesData_Exec,
                                md + begin,
                                srt.inoutUnCompressedFramesData_Exec,
                                ms + begin,
                                count);
                        else
                            zstdgpu_ExecuteSequences_Tile(
                                srt.inoutUnCompressedFramesData_Exec,
                                md,
                                ms,
                                off,
                                begin,
                                count);
                        const uint32_t bit = 1u << (owner & 31u);
                        if (owner < 32u)
                            longMatches.x &= ~bit;
                        else if (owner < 64u)
                            longMatches.y &= ~bit;
                        else if (owner < 96u)
                            longMatches.z &= ~bit;
                        else
                            longMatches.w &= ~bit;
                    }
#endif
                }
            }
            zstdgpu_ExecuteSequences_OutputBarrier();
            pending.x &= ~retired.x;
            pending.y &= ~retired.y;
            pending.z &= ~retired.z;
            pending.w &= ~retired.w;
        }
#undef zstdgpu_ExecuteSequences_MatchSrc
    }
    if (litOfs >= litEnd || dstOfs >= dstEnd)
        return;
    const uint32_t remaining = zstdgpu_MinU32(litEnd - litOfs, dstEnd - dstOfs);
    const uint32_t2 stripe = zstdgpu_ExecuteSequences_Stripe(dstOfs, remaining, lane, width);
    const uint32_t begin = stripe.x;
    uint32_t count = stripe.y;
    if (!rle)
        count = zstdgpu_MinU32(count, litOfs + begin < litBufEnd ? litBufEnd - litOfs - begin : 0u);
    if (rle)
        zstdgpu_ExecuteSequences_Fill(srt.inoutUnCompressedFramesData_Exec, dstOfs + begin, count, symbol);
    else
        zstdgpu_ExecuteSequences_Copy(
            srt.inoutUnCompressedFramesData_Exec,
            dstOfs + begin,
            literals,
            litOfs + begin,
            count);
    zstdgpu_ExecuteSequences_OutputBarrier();
}

static void zstdgpu_ShaderEntry_ExecuteSequences(
    ZSTDGPU_PARAM_INOUT(zstdgpu_ExecuteSequences_SRT) srt,
    uint32_t groupId,
    uint32_t threadId)
{
    const uint32_t frames = srt.inCounters[0].Frames;
    if (groupId >= frames || WaveReadLaneFirst(threadId) >= WaveGetLaneCount())
        return;
    const uint32_t streams = srt.inCounters[0].Seq_Streams;
    const uint32_t first = srt.inPerFrameBlockCountCMP[groupId];
    const uint32_t end =
        groupId + 1u < frames ? srt.inPerFrameBlockCountCMP[groupId + 1u] : srt.inCounters[0].Blocks_CMP;
    // The `_Exec` root views are not bounds-checked, unlike the typed views the original executor used: clamp every
    // block to the typed views' extents so corrupt offsets cannot reach past a buffer.
    uint32_t outBytes = 0u;
    uint32_t litBytes = 0u;
    uint32_t cmpBytes = 0u;
    srt.inoutUnCompressedFramesData.GetDimensions(outBytes);
    srt.inDecompressedLiterals.GetDimensions(litBytes);
    srt.inCompressedData.GetDimensions(cmpBytes);
    ZSTDGPU_LOOP for (uint32_t b = first; b < end; ++b)
    {
        const uint32_t block = srt.inGlobalBlockIndexPerCmpBlock[b];
        const uint32_t dstOfs = srt.inBlockDestOffs[block];
        if (dstOfs == ~0u)
            break;
        if (dstOfs >= outBytes)
            continue;
        uint32_t prevSize = 0u;
        ZSTDGPU_BRANCH if (block != 0u) prevSize = srt.inBlockSizePrefix[block - 1u];
        const uint32_t dstEnd = dstOfs + zstdgpu_MinU32(srt.inBlockSizePrefix[block] - prevSize, outBytes - dstOfs);
        const zstdgpu_CompressedBlockData info = srt.inCompressedBlocks[b];
        uint32_t seqIdx = 0u;
        uint32_t seqEnd = 0u;
        ZSTDGPU_BRANCH if (info.seqStreamIndex != ~0u)
        {
            seqIdx = srt.inPerSeqStreamSeqStart[info.seqStreamIndex];
            ZSTDGPU_BRANCH if (info.seqStreamIndex + 1u < streams) seqEnd =
                srt.inPerSeqStreamSeqStart[info.seqStreamIndex + 1u];
            else seqEnd = srt.inCounters[0].Seq_Streams_DecodedItems;
        }
        const uint32_t type = WaveReadLaneFirst(zstdgpu_DecodeLitType(info.literal.size));
        const uint32_t size = zstdgpu_DecodeLitSize(info.literal.size);
        if (zstdgpu_IsLitTypeCmp(type))
            zstdgpu_ExecuteSequences_Lit(
                srt,
                srt.inDecompressedLiterals_Exec,
                litBytes,
                info.literal.offs,
                size,
                false,
                0u,
                dstOfs,
                dstEnd,
                seqIdx,
                seqEnd,
                0u);
        else
            zstdgpu_ExecuteSequences_Lit(
                srt,
                srt.inCompressedData_Exec,
                cmpBytes,
                zstdgpu_IsLitTypeRle(type) ? 0u : info.literal.offs,
                size,
                zstdgpu_IsLitTypeRle(type),
                info.literal.offs,
                dstOfs,
                dstEnd,
                seqIdx,
                seqEnd,
                0u);
    }
}

#endif // ZSTDGPU_EXECUTE_SEQUENCES_H
