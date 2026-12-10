/**
 * ZstdGpuParseFramesWarmSource.hlsl
 *
 * A compute shader that streams the compressed source through the L2 while [Parse Frames :: Count Blocks] walks
 * the frames (see `zstdgpu_ShaderEntry_WarmSource`). Dispatched only when the source is in system memory. It binds
 * with the ParseFrames SRT but has its own pipeline state and root signature objects.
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

#include "../zstdgpu_shaders.h"
#include "../srt_headers/ZstdGpuSrt_ParseFrames.h"

#ifdef __XBOX_SCARLETT
#define __XBOX_ENABLE_WAVE32 1
#endif

[RootSignature(ZSTDGPU_SRT_RS_ParseFrames)]
[numthreads(kzstdgpu_TgSizeX_WarmSource, 1, 1)]
void main(uint i : SV_DispatchThreadId)
{
    zstdgpu_ParseFrames_SRT srt;

    zstdgpu_Srt_Fill(srt);

    zstdgpu_ShaderEntry_WarmSource(srt, i);
}
