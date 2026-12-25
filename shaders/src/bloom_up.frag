#version 460
//
// Created by Claude Opus 5.5 on 2026-12-23.
//
// Bloom upsample: 3x3 tent over the coarser level, added to this level's downsample.

layout (set = 0, binding = 0) uniform sampler2D coarser;
layout (set = 0, binding = 1) uniform sampler2D level;
layout (location = 0) in vec2 inUV;
layout (location = 0) out vec4 outColor;

void main() {
    vec2 t = 1.0 / vec2(textureSize(coarser, 0));
    vec3 c = textureLod(coarser, inUV, 0.0).rgb * 4.0;
    c += (textureLod(coarser, inUV + vec2(t.x, 0), 0.0).rgb + textureLod(coarser, inUV - vec2(t.x, 0), 0.0).rgb +
          textureLod(coarser, inUV + vec2(0, t.y), 0.0).rgb + textureLod(coarser, inUV - vec2(0, t.y), 0.0).rgb) * 2.0;
    c += textureLod(coarser, inUV + t, 0.0).rgb + textureLod(coarser, inUV - t, 0.0).rgb +
         textureLod(coarser, inUV + vec2(t.x, -t.y), 0.0).rgb + textureLod(coarser, inUV + vec2(-t.x, t.y), 0.0).rgb;
    outColor = vec4(textureLod(level, inUV, 0.0).rgb + c / 16.0, 1.0);
}
