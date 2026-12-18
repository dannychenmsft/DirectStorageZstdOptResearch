/**
 * ZstdGpuExecuteSequences.hlsl
 *
 * A compute shader that executes sequences.
 *
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 * THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
 * ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
 * IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
 * PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
 *
 * Advanced Technology Group (ATG)
 * Author(s):   Pavel Martishevsky (pamartis@microsoft.com)
 */

#include "../zstdgpu_shaders.h"

#include "../srt_headers/ZstdGpuSrt_ExecuteSequences.h"

groupshared uint32_t Lds[kzstdgpu_ExecuteSequences_LdsSize];
#define ZSTDGPU_LDS Lds
#include "../zstdgpu_lds_hlsl.h"

[RootSignature(ZSTDGPU_SRT_RS_ExecuteSequences)]
// Two waves per group (one without source warming): the first executes the frame's sequences, the second warms the lines
// they read. Waves past them (when the GPU wave is narrower than 'MAX_COPY_SIZE') retire in zstdgpu_ShaderEntry_ExecuteSequences.
[numthreads(MAX_COPY_SIZE * (1 + ZSTDGPU_SHADER_WARM_SOURCE), 1, 1)]
void main(uint groupId : SV_GroupId, uint i : SV_GroupThreadId)
{
    zstdgpu_ExecuteSequences_SRT srt;
    zstdgpu_Srt_Fill(srt);

    zstdgpu_ShaderEntry_ExecuteSequences(srt, groupId, i);
}
