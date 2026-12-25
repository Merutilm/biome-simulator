#version 460
#define FIRST
//
// Created by Claude Opus 5.5 on 2026-12-23.
//
// Bloom downsample (Jimenez, "Next generation post processing in Call of Duty: AW"): 13 bilinear taps in 5 overlapping
// boxes. FIRST (specialization of this shader through #define in bloom_down_first.frag): Karis average per box and
// a radiance clamp, so the sun disc and specular sparkles do not turn into flickering blobs.

layout (set = 0, binding = 0) uniform sampler2D source;
layout (location = 0) in vec2 inUV;
layout (location = 0) out vec4 outColor;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

vec3 box(vec3 a, vec3 b, vec3 c, vec3 d) {
#ifdef FIRST
    float wa = 1.0 / (1.0 + luma(a)), wb = 1.0 / (1.0 + luma(b)), wc = 1.0 / (1.0 + luma(c)), wd = 1.0 / (1.0 + luma(d));
    return (a * wa + b * wb + c * wc + d * wd) / (wa + wb + wc + wd);
#else
    return (a + b + c + d) * 0.25;
#endif
}

vec3 tap(vec2 uv) {
    vec3 c = textureLod(source, uv, 0.0).rgb;
#ifdef FIRST
    c = min(c, vec3(400.0));
#endif
    return c;
}

void main() {
    vec2 t = 1.0 / vec2(textureSize(source, 0));
    vec3 a = tap(inUV + t * vec2(-2, -2)), b = tap(inUV + t * vec2(0, -2)), c = tap(inUV + t * vec2(2, -2));
    vec3 d = tap(inUV + t * vec2(-1, -1)), e = tap(inUV + t * vec2(1, -1));
    vec3 f = tap(inUV + t * vec2(-2, 0)), g = tap(inUV), h = tap(inUV + t * vec2(2, 0));
    vec3 i = tap(inUV + t * vec2(-1, 1)), j = tap(inUV + t * vec2(1, 1));
    vec3 k = tap(inUV + t * vec2(-2, 2)), l = tap(inUV + t * vec2(0, 2)), m = tap(inUV + t * vec2(2, 2));
    vec3 color = box(d, e, i, j) * 0.5 + (box(a, b, f, g) + box(b, c, g, h) + box(f, g, k, l) + box(g, h, l, m)) * 0.125;
    outColor = vec4(color, 1.0);
}
