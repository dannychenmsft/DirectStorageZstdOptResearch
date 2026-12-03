/**
 * ZstdGpuParseFrames.hlsl
 *
 * A compute shader that parses Zstd frames.
 * The shader maps one frame to a single thread.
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
#include "../srt_headers/ZstdGpuSrt_ParseFrames.h"

[RootSignature(ZSTDGPU_SRT_RS_ParseFrames)]
[numthreads(kzstdgpu_TgSizeX_ParseCompressedBlocks, 1, 1)]
void main(uint i : SV_DispatchThreadId)
{
    zstdgpu_ParseFrames_SRT srt;

    zstdgpu_Srt_Fill(srt);

    zstdgpu_ShaderEntry_ParseFrames(srt, i);
}
