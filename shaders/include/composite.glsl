//
// Created by Claude Opus 5.5 on 2026-12-24.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Upsampling of the quarter-resolution volumetric passes (light shafts, clouds) onto the scene, shared by the TAA
// resolve and the DLSS input pass. The including shader declares `sampler2D sceneDepth` (internal resolution) first.

#include "quarter_depth.glsl"

// tent-filtered quarter-resolution input (the passes are jittered per pixel and frame)
vec4 quarter(sampler2D tex, vec2 uv) {
    vec2 texel = 1.0 / vec2(textureSize(tex, 0));
    vec4 s = texture(tex, uv) * 0.25;
    s += (texture(tex, uv + vec2(texel.x, 0)) + texture(tex, uv - vec2(texel.x, 0)) +
          texture(tex, uv + vec2(0, texel.y)) + texture(tex, uv - vec2(0, texel.y))) * 0.125;
    s += (texture(tex, uv + texel) + texture(tex, uv - texel) + texture(tex, uv + vec2(texel.x, -texel.y)) +
          texture(tex, uv + vec2(-texel.x, texel.y))) * 0.0625;
    return s;
}

// scene colour behind the clouds and the air of the light shaft pass. Negative shafts take the sun's halo out of the
// fog of shadowed air: they belong to the scene behind the clouds.
vec3 compositeAir(vec3 scene, vec4 cloud, vec4 shafts) {
    vec3 behind = max(scene + min(shafts.rgb, vec3(0.0)), vec3(0.0));
    return (behind * cloud.a + cloud.rgb) * shafts.a + max(shafts.rgb, vec3(0.0));
}

// depth-aware upsampling of a quarter-resolution input (joint bilateral over the 2x2 low-res texels): at silhouettes
// a texel marched up to the far mountain or the sky does not bleed onto the near ridge and the reverse
float viewDepth(float d) { return 0.1 / max(1.0 - d, 1e-7); } // ~linear depth (near plane 0.1 m, far >> near)

/**
 * The input at the nearest places around p (texels) where the scene lies about as far away as z: in rings, each twice as wide as
 * the last. a below 0: nowhere. Far away rain and clouds change little with the distance: a place several times as far counts a little.
 */
vec4 quarterElsewhere(sampler2D tex, vec2 p, float z) {
    const int RINGS = 5, PLACES = 8;
    vec2 size = vec2(textureSize(tex, 0));
    vec4 sum = vec4(0.0);
    float found = 0.0;
    for (int i = 0; i < RINGS * PLACES && (found < 0.8 || i % PLACES != 0); ++i) {
        float angle = 0.7853982 * (float(i % PLACES) + 0.5 * float(i / PLACES));
        ivec2 c = ivec2(floor(p + 2.0 * exp2(float(i / PLACES)) * vec2(cos(angle), sin(angle)) + 0.5));
        if (all(greaterThanEqual(c, ivec2(0))) && all(lessThan(c, ivec2(size)))) {
            float zc = viewDepth(quarterDepth(sceneDepth, (vec2(c) + 0.5) / size));
            float w = min(z, zc) / max(z, zc);
            w = w > 0.15 ? w * w : 0.0;
            sum += texelFetch(tex, c, 0) * w;
            found += w;
        }
    }
    return found > 0.0 ? sum / found : vec4(-1.0);
}

vec4 quarterBilateral(sampler2D tex, vec2 uv, float depth) {
    // 3x3 low-res texels, tent weights (wider than bilinear: smooths the per-pixel march jitter), depth-weighted
    vec2 size = vec2(textureSize(tex, 0));
    vec2 p = uv * size - 0.5;
    ivec2 b = ivec2(floor(p + 0.5));
    float z = viewDepth(depth);
    vec4 sum = vec4(0.0);
    float wsum = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 c = clamp(b + ivec2(x, y), ivec2(0), ivec2(size) - 1);
            vec2 d = abs(vec2(c) - p);
            float tent = max(1.5 - d.x, 0.0) * max(1.5 - d.y, 0.0);
            float zc = viewDepth(quarterDepth(sceneDepth, (vec2(c) + 0.5) / size));
            float w = tent * exp(-abs(zc - z) / max(z, 1e-3) * 12.0) + tent * 1e-4;
            sum += texelFetch(tex, c, 0) * w;
            wsum += w;
        }
    }

    // a gap in a crown, narrower than a texel: all of them saw the leaves, and the sky behind would shine without its clouds
    if (wsum < 0.02) {
        vec4 elsewhere = quarterElsewhere(tex, p, z);
        if (elsewhere.a >= 0.0) return elsewhere;
    }
    return sum / max(wsum, 1e-8);
}

