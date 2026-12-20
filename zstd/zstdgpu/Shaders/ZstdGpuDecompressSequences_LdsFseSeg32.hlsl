/**
 * ZstdGpuDecompressSequences_LdsFseSeg32.hlsl
 *
 * A compute shader that decompresses one FSE-compressed sequences stream per TG from LL/OF/ML decode tables
 * it builds in LDS, splitting long streams into segments decoded by separate lanes.
 *
 * The TG must be a single wave, so this variant targets hardware that runs 32-thread groups as one wave.
 *
 * Copyright (c) Microsoft. All rights reserved.
 * This code is licensed under the MIT License (MIT).
 * THIS CODE IS PROVIDED *AS IS* WITHOUT WARRANTY OF
 * ANY KIND, EITHER EXPRESS OR IMPLIED, INCLUDING ANY
 * IMPLIED WARRANTIES OF FITNESS FOR A PARTICULAR
 * PURPOSE, MERCHANTABILITY, OR NON-INFRINGEMENT.
 */

#ifdef __XBOX_SCARLETT
#define __XBOX_ENABLE_WAVE32 1
#endif

#include "../zstdgpu_shaders.h"

#include "../srt_headers/ZstdGpuSrt_DecompressSequences.h"

groupshared uint32_t Lds[kzstdgpu_DecompressSequences_LdsFseSeg_LdsSize];
#define ZSTDGPU_LDS Lds
#include "../zstdgpu_lds_hlsl.h"

[RootSignature(ZSTDGPU_SRT_RS_DecompressSequences)]
[numthreads(32, 1, 1)]
void main(uint32_t2 groupId2 : SV_GroupId, uint i : SV_GroupThreadId)
{
    zstdgpu_DecompressSequences_SRT srt;
    zstdgpu_Srt_Fill(srt);
    const uint32_t groupId = zstdgpu_ConvertTo32BitGroupId(groupId2, srt.tgOffset);

    zstdgpu_ShaderEntry_DecompressSequences_LdsFseSeg(srt, groupId, i, 32);
}
