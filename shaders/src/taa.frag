#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Composite + temporal upscaling (TAAU). The scene is rendered with a sub-pixel Halton jitter; here the light shafts /
// forest air (quarter resolution) and the clouds (quarter resolution) are composited, then blended with the
// reprojected history (previous TAA output, camera reprojection from depth). History rejection: clip to the YCoCg
// colour box (mean +- 1.25 sigma) of the current 3x3 neighbourhood and four places around it; luma-weighted blend (no HDR fireflies).
// alpha: sun visibility for the flare (0 = sky with the sun unobstructed), from scene alpha and cloud transmittance.

#include "frame_data.glsl"

layout (set = 0, binding = 0) uniform sampler2D sceneColor;
layout (set = 0, binding = 1) uniform sampler2D lightShafts; // quarter: rgb in-scattering, a forest air transmittance
layout (set = 0, binding = 2) uniform sampler2D clouds;      // quarter: rgb in-scattering, a transmittance
layout (set = 0, binding = 3) uniform sampler2D sceneDepth;
layout (set = 0, binding = 4) uniform sampler2D history;     // previous frame's output (other frame-in-flight image)
layout (std430, set = 0, binding = 5) readonly buffer Frames { FrameData frames[]; };

layout (set = 0, binding = 6) uniform sampler2D plantFlow; // MF_FLOW

layout (push_constant) uniform Push {
    uvec4 slot; // x: frame data slot, y: TAA enabled
} pc;

layout (location = 0) in vec2 inUV;
layout (location = 0) out vec4 outColor;

vec3 toYCoCg(vec3 c) {
    return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25)));
}

vec3 fromYCoCg(vec3 c) {
    return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

#include "composite.glsl"

vec3 tonemapWeight(vec3 c) { return c / (1.0 + max(max(c.r, c.g), c.b)); }
vec3 untonemap(vec3 c) {
    c = clamp(c, vec3(0.0), vec3(0.995)); // the clipped history can leave the tonemapped range
    return c / (1.0 - max(max(c.r, c.g), c.b));
}

// Catmull-Rom history sample (5 bilinear taps, Jimenez 2016)
vec3 sampleHistory(vec2 uv) {
    vec2 size = vec2(textureSize(history, 0));
    vec2 pos = uv * size;
    vec2 c = floor(pos - 0.5) + 0.5;
    vec2 f = pos - c;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 tc0 = (c - 1.0) / size, tc3 = (c + 2.0) / size, tc12 = (c + w2 / w12) / size;
    vec3 r = texture(history, vec2(tc12.x, tc0.y)).rgb * (w12.x * w0.y) +
             texture(history, vec2(tc0.x, tc12.y)).rgb * (w0.x * w12.y) +
             texture(history, tc12).rgb * (w12.x * w12.y) +
             texture(history, vec2(tc3.x, tc12.y)).rgb * (w3.x * w12.y) +
             texture(history, vec2(tc12.x, tc3.y)).rgb * (w12.x * w3.y);
    float norm = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(r / norm, vec3(0.0));
}

void main() {
    FrameData fd = frames[pc.slot.x];
    // TAAU: the scene is rendered at the internal resolution (render scale) and resolved here at the output
    // resolution. Input texel i holds the jittered sample at ndc((i + 0.5) / inSize); its unjittered screen position
    // is uv_i = (i + 0.5) / inSize - jitter.
    ivec2 inSize = textureSize(sceneColor, 0);
    vec2 outSize = vec2(textureSize(history, 0));
    vec2 pIn = (inUV + fd.jitter.xy) * vec2(inSize) - 0.5; // output pixel centre in input texel space
    ivec2 pixel = clamp(ivec2(floor(pIn + 0.5)), ivec2(0), inSize - 1); // nearest input sample
    float pixelDepth = texelFetch(sceneDepth, pixel, 0).r;

    // the clouds before the samples much farther away than this one, or nearer: the sky beside a leaf, or the leaf beside the sky
    float z = viewDepth(pixelDepth), depths[9], closest = pixelDepth, farthest = pixelDepth;
    for (int i = 0; i < 4; ++i) {
        // the 2x2 samples around a corner of this one: a row of the 3x3 and the next one
        ivec2 corner = ivec2(i & 1, i >> 1);
        vec4 four = textureGather(sceneDepth, vec2(pixel + corner) / vec2(inSize));
        int first = 3 * corner.y + corner.x;
        depths[first] = four.w;
        depths[first + 1] = four.z;
        depths[first + 3] = four.x;
        depths[first + 4] = four.y;
        closest = min(closest, min(min(four.x, four.y), min(four.z, four.w)));
        farthest = max(farthest, max(max(four.x, four.y), max(four.z, four.w)));
    }
    float other = z < 0.6 * viewDepth(farthest) ? farthest : viewDepth(closest) < 0.6 * z ? closest : pixelDepth;

    // the depth halfway between the two, as many times as far as the one as the other is as far as it
    float between = 1.0 - 0.1 / sqrt(z * viewDepth(other));
    QuarterLayers air = quarterLayers(lightShafts, clouds, inUV, pixelDepth, other);
    vec4 shafts = air.shafts, cloud = air.cloud;
    vec4 center = texelFetch(sceneColor, pixel, 0);
    // composite: clouds are marched only up to the scene depth, so they lie in front of the surface
    if (pc.slot.z == 2u) { // channel diagnostics: r cloud transmittance, g forest air transmittance, b scene luminance
        float l = dot(center.rgb, vec3(0.2126, 0.7152, 0.0722));
        outColor = vec4(cloud.a * 0.3, shafts.a * 0.3, l / (1.0 + l) * 0.3, 1.0);
        return;
    }
    if (pc.slot.z == 1u) { // NaN / Inf diagnostics (BIOME_SIM_DEBUG_NAN)
        bool bc = any(isnan(center)) || any(isinf(center));
        bool bk = any(isnan(cloud)) || any(isinf(cloud));
        bool bs = any(isnan(shafts)) || any(isinf(shafts));
        if (bc || bk || bs) {
            outColor = vec4(bc ? 50.0 : 0.0, bk ? 50.0 : 0.0, bs ? 50.0 : 0.0, 1.0);
            return;
        }
    }
    // current frame: Gaussian reconstruction over the 3x3 input samples around the output pixel (radius in input
    // texels; at 100 % scale this is close to the nearest sample), neighbourhood statistics from the same samples
    vec3 sum = vec3(0.0), m1 = vec3(0.0), m2 = vec3(0.0);
    float wSum = 0.0, nearest = 1e9;

    // the nine, a: as in the picture (above 1 in a shadow: shadowAlpha in terrain_shading.glsl)
    vec4 nine[9];
    float darkest = 0.0, brightest = 2.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 c = clamp(pixel + ivec2(x, y), ivec2(0), inSize - 1);
            bool nearOther = (depths[3 * y + x + 4] > between) == (other > between);
            vec4 seen = texelFetch(sceneColor, c, 0);
            vec3 col = compositeAir(seen.rgb, nearOther ? air.cloudOther : cloud, shafts);
            vec2 d = vec2(pixel + ivec2(x, y)) - pIn;
            float d2 = dot(d, d);
            nearest = min(nearest, d2);
            float w = exp(-2.2 * d2);
            col = tonemapWeight(col);
            sum += col * w;
            wSum += w;
            nine[3 * y + x + 4] = vec4(col, seen.a);
            darkest = max(darkest, seen.a);
            brightest = min(brightest, seen.a);
            vec3 yc = toYCoCg(col);
            m1 += yc;
            m2 += yc * yc;
        }
    }

    // the soft edge of a shadow: every ray was lit or not, and single pixels would leave a lattice of dots that the average of the
    // frames does not take away. Both kinds get the mean light of the nine, but keep what their own places look like
    if (darkest > 1.5 && brightest < 1.25) {
        vec4 sunny = vec4(0.0), shady = vec4(0.0);
        vec3 sunnySum = vec3(0.0), shadySum = vec3(0.0);
        float soft = 0.0;
        for (int i = 0; i < 9; ++i) {
            float zc = viewDepth(depths[i]);
            if (min(z, zc) > 0.9 * max(z, zc)) {
                vec2 d = vec2(pixel + ivec2(i % 3, i / 3) - 1) - pIn;
                float w = exp(-2.2 * dot(d, d));
                bool shaded = nine[i].a > 1.25;
                if (shaded) {
                    shady += vec4(nine[i].rgb, 1.0);
                    shadySum += nine[i].rgb * w;
                    soft += clamp(2.0 * nine[i].a - 3.0, 0.0, 1.0);
                } else {
                    sunny += vec4(nine[i].rgb, 1.0);
                    sunnySum += nine[i].rgb * w;
                }
            }
        }

        // one kind alone: nothing to even out
        float both = sunny.a > 0.0 && shady.a > 0.0 ? 1.0 : 0.0;
        sunny.a = max(sunny.a, 1e-4);
        shady.a = max(shady.a, 1e-4);
        vec3 mean = (sunny.rgb + shady.rgb) / (sunny.a + shady.a);
        vec3 even = sunnySum * mean * sunny.a / max(sunny.rgb, vec3(1e-4)) + shadySum * mean * shady.a / max(shady.rgb, vec3(1e-4));
        sum += (even - sunnySum - shadySum) * both * soft / shady.a;
    }
    vec3 current = untonemap(sum / max(wSum, 1e-6));
    float sunVisibility = (1.0 - clamp(center.a, 0.0, 1.0)) * cloud.a; // 1: open sky with no cloud
    if (pc.slot.y == 0u || fd.cameraDelta.w < 0.5) {
        outColor = vec4(current, 1.0 - sunVisibility);
        return;
    }

    // motion of the nearest sample: its camera-relative position (jittered inverse at the sample's own ndc), the
    // previous camera's clip space, minus the sample's unjittered screen position. Sky (far plane): direction only.
    vec2 sampleUV = (vec2(pixel) + 0.5) / vec2(inSize);
    vec2 ndc = sampleUV * 2.0 - 1.0;
    bool sky = pixelDepth >= 0.999999;
    vec4 hp = fd.invViewProj * vec4(ndc, sky ? 0.5 : pixelDepth, 1.0);
    vec3 rel = hp.xyz / hp.w;
    vec4 prevClip = sky ? fd.prevViewProj * vec4(normalize(rel), 0.0) : fd.prevViewProj * vec4(rel + fd.cameraDelta.xyz, 1.0);
    vec2 prevSampleUV = prevClip.xy / prevClip.w * 0.5 + 0.5;
    vec2 prevUV = inUV + (prevSampleUV - (sampleUV - fd.jitter.xy));

    // plants in the wind: the pixels beside a thin trunk or a leaf come along with it, too
    ivec2 front = pixel;
    float frontDepth = pixelDepth;
    for (int i = 0; i < 4; ++i) {
        ivec2 c = clamp(pixel + ivec2((i & 1) * 2 - 1, (i & 2) - 1), ivec2(0), inSize - 1);
        float d = depths[2 * (i & 1) + 3 * (i & 2)];
        if (d < frontDepth) {
            front = c;
            frontDepth = d;
        }
    }
    prevUV -= texelFetch(plantFlow, front, 0).rg * fd.jitter.z;
    if (!(prevClip.w > 0.0) || any(isnan(prevUV)) || any(lessThan(prevUV, vec2(0.0))) || any(greaterThan(prevUV, vec2(1.0)))) {
        outColor = vec4(current, 1.0 - sunVisibility);
        return;
    }
    vec3 histRgb = sampleHistory(prevUV);
    if (any(isnan(histRgb)) || any(isinf(histRgb))) histRgb = current;
    vec3 hist = toYCoCg(tonemapWeight(histRgb));
    vec3 middle = m1 / 9.0;
    vec3 extent = 1.25 * sqrt(max(m2 / 9.0 - middle * middle, vec3(0.0)));
    vec3 unit = abs(hist - middle) / max(extent, vec3(1e-5));
    float maxUnit = max(unit.x, max(unit.y, unit.z));

    // clip toward the box centre (not a per-channel clamp: avoids hue shifts)
    float motion = length((prevUV - inUV) * outSize);

    // in a picture that stands still not all at once: a ghost is gone within some frames, the last rays of a soft shadow stay. In its
    // edge few rays of a frame meet the sun: where none of the nine did, the history would be cut back to black
    if (maxUnit > 1.0) hist = middle + (hist - middle) * mix(1.0 / maxUnit, 1.0, (darkest > 1.5 ? 0.85 : 0.6) * (1.0 - smoothstep(0.1, 1.0, motion)));

    vec3 cur = toYCoCg(tonemapWeight(current));
    // faster convergence when the pixel moved a lot (less smearing); upscaled: the current frame counts more when
    // one of its samples lies close to this output pixel (sample distance in output pixels)
    float alpha = mix(0.1, 0.25, clamp(motion / 8.0, 0.0, 1.0));
    float scale = outSize.x / float(inSize.x);
    float confidence = exp(-2.0 * nearest * scale * scale);
    alpha *= mix(0.5, 1.4, confidence);
    vec3 result = untonemap(fromYCoCg(mix(hist, cur, clamp(alpha, 0.03, 0.4))));
    if (pc.slot.z == 3u) {
        float lr = dot(result, vec3(0.3333)), lc = dot(current, vec3(0.3333));
        if (any(isnan(result)) || any(isinf(result))) { outColor = vec4(50.0, 0.0, 50.0, 1.0); return; }
        if (lr < 0.2 * lc) { outColor = vec4(0.0, 50.0, 0.0, 1.0); return; }
        if (lr > 5.0 * lc) { outColor = vec4(50.0, 50.0, 0.0, 1.0); return; }
        if (any(isnan(histRgb))) { outColor = vec4(0.0, 0.0, 50.0, 1.0); return; }
    }
    outColor = vec4(max(result, vec3(0.0)), 1.0 - sunVisibility);
}
