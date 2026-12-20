/**
 * ZstdGpuExecuteSequences32_WaveOrdered.hlsl
 *
 * The `ZstdGpuExecuteSequences32.hlsl` variant for hardware whose UAV fences are expensive (Intel). Cross-lane reads
 * of the frame's output rely on the owning wave's memory operations completing in program order instead of a fence per
 * retirement round.
 *
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 * THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
 * ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
 * IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
 * PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
 */

#define MAX_COPY_SIZE 32
#define ZSTDGPU_EXECUTE_SEQUENCES_SLOTS 1u
#define ZSTDGPU_EXECUTE_SEQUENCES_WAVE_ORDERED
#include "ZstdGpuExecuteSequences.hlsli"
