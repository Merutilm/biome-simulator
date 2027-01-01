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

/** What lies in front of a depth at uv, in the two quarter resolution inputs. */
struct QuarterLayers {
    vec4 shafts;
    vec4 cloud;

    // the clouds in front of another depth there
    vec4 cloudOther;
};

/**
 * Both inputs (sum.shafts, sum.cloud) at the nearest places around p (texels) where the scene lies about as far away as z: in rings, each
 * twice as wide as the last. False: nowhere. Far away rain and clouds change little with the distance: a place several times as far
 * counts a little.
 */
bool quarterElsewhere(sampler2D lightShafts, sampler2D clouds, vec2 p, float z, out QuarterLayers sum) {
    const int RINGS = 5, PLACES = 4;
    vec2 size = vec2(textureSize(clouds, 0));
    sum = QuarterLayers(vec4(0.0), vec4(0.0), vec4(0.0));
    float found = 0.0;
    [[dont_unroll]] for (int i = 0; i < RINGS * PLACES && (found < 0.8 || i % PLACES != 0); ++i) {
        float angle = 1.5707963 * (float(i % PLACES) + 0.5 * float(i / PLACES));
        ivec2 c = ivec2(floor(p + 2.0 * exp2(float(i / PLACES)) * vec2(cos(angle), sin(angle)) + 0.5));
        if (all(greaterThanEqual(c, ivec2(0))) && all(lessThan(c, ivec2(size)))) {
            float zc = viewDepth(quarterDepth(sceneDepth, (vec2(c) + 0.5) / size));
            float w = min(z, zc) / max(z, zc);
            w = w > 0.15 ? w * w : 0.0;
            sum.shafts += texelFetch(lightShafts, c, 0) * w;
            sum.cloud += texelFetch(clouds, c, 0) * w;
            found += w;
        }
    }
    sum.shafts /= max(found, 1e-8);
    sum.cloud /= max(found, 1e-8);
    return found > 0.0;
}

/**
 * Both inputs for the depths of the scene at uv. other: a second depth there, or the same again. All texels are looked up once for
 * everything.
 */
QuarterLayers quarterLayers(sampler2D lightShafts, sampler2D clouds, vec2 uv, float depth, float other) {
    // 3x3 low-res texels, tent weights (wider than bilinear: smooths the per-pixel march jitter), depth-weighted
    vec2 size = vec2(textureSize(clouds, 0)), shift = 0.25 / vec2(textureSize(sceneDepth, 0));
    vec2 p = uv * size - 0.5;
    ivec2 b = ivec2(floor(p + 0.5));
    vec2 z = vec2(viewDepth(depth), viewDepth(other)), weights = vec2(0.0);
    QuarterLayers sum = QuarterLayers(vec4(0.0), vec4(0.0), vec4(0.0));
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 c = clamp(b + ivec2(x, y), ivec2(0), ivec2(size) - 1);
            vec2 d = abs(vec2(c) - p);
            float tent = max(1.5 - d.x, 0.0) * max(1.5 - d.y, 0.0);
            float zc = viewDepth(textureLod(sceneDepth, (vec2(c) + 0.5) / size + shift, 0.0).r);
            vec2 w = tent * (exp(-abs(zc - z) / max(z, 1e-3) * 12.0) + 1e-4);
            vec4 cloud = texelFetch(clouds, c, 0);
            sum.shafts += texelFetch(lightShafts, c, 0) * w.x;
            sum.cloud += cloud * w.x;
            sum.cloudOther += cloud * w.y;
            weights += w;
        }
    }
    sum.shafts /= max(weights.x, 1e-8);
    sum.cloud /= max(weights.x, 1e-8);
    sum.cloudOther /= max(weights.y, 1e-8);

    // a gap in a crown, narrower than a texel: all of them saw the leaves, and the sky behind would shine without its clouds
    const float NOWHERE = 0.02;
    bool mine = weights.x < NOWHERE;
    QuarterLayers elsewhere;
    if ((mine || weights.y < NOWHERE) && quarterElsewhere(lightShafts, clouds, p, mine ? z.x : z.y, elsewhere)) {
        if (mine) {
            sum.shafts = elsewhere.shafts;
            sum.cloud = elsewhere.cloud;
            if (other == depth) sum.cloudOther = elsewhere.cloud;
        } else {
            sum.cloudOther = elsewhere.cloud;
        }
    }
    return sum;
}
