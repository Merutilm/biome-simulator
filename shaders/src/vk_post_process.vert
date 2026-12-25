#version 460
//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// Required by vkh::GeneralPostProcessGraphicsPipelineConfigurator (identity quad, vkh::Vertex layout).

layout (location = 0) in vec3 inPosition;
layout (location = 1) in vec3 inColor;
layout (location = 2) in vec2 inTexcoord;

layout (location = 0) out vec2 outUV;

void main() {
    // derive uv from the NDC position: Vulkan NDC y = -1 is the top row, which is uv.y = 0
    outUV = inPosition.xy * 0.5 + 0.5;
    gl_Position = vec4(inPosition, 1.0);
}
