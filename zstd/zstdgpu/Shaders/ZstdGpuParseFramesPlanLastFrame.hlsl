/**
 * ZstdGpuParseFramesPlanLastFrame.hlsl
 *
 * The `ZstdGpuParseFrames.hlsl` variant used by a partial decode's stage 0 dispatches ([Parse Frames :: Count
 * Blocks] and [Parse Frames :: Plan Last Frame]): the count pass also plans the last frame in LDS (see
 * `zstdgpu_ParseFrames_PlanLastFrameInGroup`), and the planning dispatch applies that plan instead of walking
 * the frame again. The block-output pass keeps `ZstdGpuParseFrames.hlsl`, which has neither the LDS nor the
 * planning code. The variant binds with the ParseFrames SRT but has its own pipeline state and root signature
 * objects.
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

#define ZSTDGPU_PARSE_FRAMES_PLAN_LDS_BLOCKS 128u
groupshared uint GS_PlanLastFrame[2u * ZSTDGPU_PARSE_FRAMES_PLAN_LDS_BLOCKS + 5u];
#define ZSTDGPU_PARSE_FRAMES_PLAN_LDS GS_PlanLastFrame

#include "ZstdGpuParseFrames.hlsl"
