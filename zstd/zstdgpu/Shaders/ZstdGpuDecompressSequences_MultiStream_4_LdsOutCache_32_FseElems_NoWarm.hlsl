/**
 * ZstdGpuDecompressSequences_MultiStream_4_LdsOutCache_32_FseElems_NoWarm.hlsl
 *
 * The `ZstdGpuDecompressSequences_MultiStream_4_LdsOutCache_32_FseElems.hlsl` variant without source warming (see
 * `ZSTDGPU_WARM_SOURCE`).
 *
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 * THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
 * ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
 * IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
 * PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
 *
 * Advanced Technology Group (ATG)
 */

#define ZSTDGPU_WARM_SOURCE 0
#define kzstdgpu_DecompressSequences_FseArena 0
#define kzstdgpu_DecompressSequences_ThreadsPerStream 4
#define kzstdgpu_DecompressSequences_LdsStoreCache_DwCount 32
#include "ZstdGpuDecompressSequences_MultiStream_LdsOutCache.hlsli"
