/**
 * ZstdGpuDecompressSequences_MultiStream_64_LdsOutCache_128_NoWarm.hlsl
 *
 * The `ZstdGpuDecompressSequences_MultiStream_64_LdsOutCache_128.hlsl` variant without source warming (see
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
#define kzstdgpu_DecompressSequences_ThreadsPerStream 64
#define kzstdgpu_DecompressSequences_LdsStoreCache_DwCount 128
#define kzstdgpu_DecompressSequences_LdsDecode 1
#include "ZstdGpuDecompressSequences_MultiStream_LdsOutCache.hlsli"
