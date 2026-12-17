/**
 * ZstdGpuDecompressSequences_SingleStream_FseArena32.hlsl
 *
 * A variant of the single-stream compute shader decompressing FSE-compressed sequences that builds
 * its stream's FSE tables in an FSE arena slot, instead of reading the tables persisted for every
 * compressed block, and decodes reading them directly from the arena.
 * Targets hardware with maximal supported wave size of 32 lanes.
 *
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 * THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
 * ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
 * IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
 * PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
 */

#define kzstdgpu_DecompressSequences_SingleStream_NoLdsFseCache 1
#define kzstdgpu_DecompressSequences_SingleStream_FseArena 1
#define kzstdgpu_TgSizeX_DecompressSequences_SingleStream 32
#include "ZstdGpuDecompressSequences_SingleStream.hlsli"
