/**
 * ZstdGpuParseCompressedBlocks_NoWarm.hlsl
 *
 * The `ZstdGpuParseCompressedBlocks.hlsl` variant without source warming (see `ZSTDGPU_WARM_SOURCE`), for GPUs on
 * which the warm loads cost more than they save.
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
#include "ZstdGpuParseCompressedBlocks.hlsl"
