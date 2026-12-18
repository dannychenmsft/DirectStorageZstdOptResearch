/**
 * ZstdGpuExecuteSequences128_Pairs.hlsl
 *
 * The `ZstdGpuExecuteSequences128.hlsl` variant that executes each batch's sequences two at a time (see
 * `ZSTDGPU_EXECUTE_SEQUENCES_PAIRS`) and has no source warming (see `ZSTDGPU_WARM_SOURCE`), for GPUs on which fusing
 * a batch's matches into groups costs more than it saves. Its groups have one wave of up to 128 lanes and no warm wave.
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
#define ZSTDGPU_EXECUTE_SEQUENCES_PAIRS 1
#define MAX_COPY_SIZE 128
#include "ZstdGpuExecuteSequences.hlsli"
