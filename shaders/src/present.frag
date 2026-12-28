#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// TAA output (scene + clouds + forest air) -> camera motion blur -> depth of field -> bloom -> sun glare and lens flare
// -> eye adaptation exposure -> scotopic shift at night -> halation -> colour grading -> AgX
// -> Orton effect -> vignette, film grain, dither.
// The sun's visibility for the flare comes from the TAA alpha (1 - visibility: sky marked by scene alpha 0, clouds by
// their transmittance), so trees, ridges and clouds passing in front of it dim or break up the flare.

#include "frame_data.glsl"

layout (set = 0, binding = 0) uniform sampler2D sceneColor;  // TAA output, a: 1 - sun visibility
layout (set = 0, binding = 1) uniform sampler2D bloom;       // half resolution
layout (set = 0, binding = 2) uniform sampler2D sceneDepth;
layout (std430, set = 0, binding = 4) readonly buffer Exposure {
    float adapted;
    float exposure;
    float target;
    float pad;
} state;
layout (std430, set = 0, binding = 5) readonly buffer Frames { FrameData frames[]; };

// sum of the 3 widest levels of the bloom pyramid, 1/8 resolution
layout (set = 0, binding = 3) uniform sampler2D panelBlur;

layout (push_constant) uniform Push {
    mat4 viewProj;   // camera-relative, unjittered
    vec4 sunDir;     // xyz, w: intensity
    vec4 sunColor;   // rgb: direct sun colour x intensity, w: lens flare strength (0 = off)
    vec4 params;     // x: bloom strength, y: glare strength, z: scotopic enabled, w: time
    uvec4 slot;      // x: frame data slot
} pc;

layout (location = 0) in vec2 inUV;
layout (location = 0) out vec4 outColor;

const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);

// contrast on top of the tone curve, 0 .. 1, and how much brighter the brightest parts get
const float PUNCH = 0.45;
const float LIFT = 1.07;

/**
 * AgX (Troy Sobotka, polynomial fit by Benjamin Wrensch), result encoded for the display. Compared to ACES the shade keeps
 * its details and bright colours fade out late and evenly, sunlit ground does not turn into a white patch.
 * look: 0 neutral, 1 with the contrast and the saturation that the neutral curve lacks.
 */
vec3 agx(vec3 hdr, float look) {
    const mat3 INSET = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                            0.0784335999999992, 0.878468636469772, 0.0784336,
                            0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const mat3 OUTSET = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                             -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                             -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const float MIN_EV = -12.47393, MAX_EV = 4.026069;
    vec3 x = (clamp(log2(max(INSET * hdr, vec3(1e-10))), MIN_EV, MAX_EV) - MIN_EV) / (MAX_EV - MIN_EV);
    vec3 x2 = x * x, x4 = x2 * x2;
    vec3 c = 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
    c = pow(max(c, vec3(0.0)), vec3(mix(1.0, 1.6, look)));
    c = max(mix(vec3(dot(c, LUMA)), c, mix(1.0, 1.35, look)), vec3(0.0));
    c = clamp(OUTSET * c, 0.0, 1.0);

    // the curve never quite reaches white: an S-curve around the middle, bright parts gain the most
    c = mix(c, c * c * (3.0 - 2.0 * c), PUNCH * look);
    return clamp(c * mix(1.0, LIFT, look), 0.0, 1.0);
}

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

const vec3 BLOOM_DAY = vec3(1.15, 0.97, 0.90);
const vec3 BLOOM_NIGHT = vec3(0.9, 2.2, 6.0);
const float BLOOM_SATURATION = 1.9; // by day, 1: as in the scene

// out-of-focus ghost: a soft blob without an edge
float ghost(vec2 d, float radius) {
    return exp(-dot(d, d) / (radius * radius));
}

float linearDistance(FrameData fd, vec2 uv) {
    float depth = textureLod(sceneDepth, uv, 0.0).r;
    if (depth >= 0.999999) return 1e6;
    vec4 hp = fd.invViewProj * vec4(uv * 2.0 - 1.0, depth, 1.0);
    return length(hp.xyz / hp.w);
}

// the curve is darker than ACES in the mid tones
const float TONE_EXPOSURE = 2.0;

/** The landscape behind the menu: out of focus, darkened toward the colour of the hour, never too bright for the text. */
vec3 frosted(vec3 ldr, FrameData fd, vec2 uv) {
    float opacity = fd.panelShade.a * (1.0 - smoothstep(fd.panelShape.x - fd.panelShape.y, fd.panelShape.x, uv.x));
    if (opacity <= 0.0) return ldr;

    // the dim text (0.72) keeps a contrast of 4.5 : 1 up to here
    const float BRIGHTEST = 0.28;
    vec3 blurred = agx(max(texture(panelBlur, uv).rgb / 3.0, vec3(0.0)) * state.exposure * TONE_EXPOSURE, fd.look.z);
    vec3 panel = blurred * 0.42 + fd.panelShade.rgb * 0.30;
    panel *= min(1.0, BRIGHTEST / max(dot(panel, LUMA), 1e-4));
    return mix(ldr, panel, opacity);
}

void main() {
    FrameData fd = frames[pc.slot.x];
    vec2 res = vec2(textureSize(sceneColor, 0));
    float aspect = res.x / res.y;
    vec3 hdr = texture(sceneColor, inUV).rgb;
    float noise = hash12(gl_FragCoord.xy + fract(pc.params.w) * 97.0);

    // camera motion blur: per-pixel camera velocity (depth reprojection), samples along it
    if (fd.camera.z > 0.0 && fd.cameraDelta.w > 0.5) {
        float depth = textureLod(sceneDepth, inUV, 0.0).r;
        bool sky = depth >= 0.999999;
        vec4 hp = fd.invViewProj * vec4(inUV * 2.0 - 1.0, sky ? 0.5 : depth, 1.0);
        vec3 rel = hp.xyz / hp.w;
        vec4 prev = sky ? fd.prevViewProj * vec4(normalize(rel), 0.0) : fd.prevViewProj * vec4(rel + fd.cameraDelta.xyz, 1.0);
        vec2 velocity = (inUV - (prev.xy / prev.w * 0.5 + 0.5)) * fd.camera.z; // shutter fraction
        float pixels = length(velocity * res);
        if (prev.w > 0.0 && pixels > 0.75 && !isnan(pixels)) {
            velocity *= min(1.0, 40.0 / pixels); // cap the blur length
            vec3 sum = hdr;
            const int N = 8;
            for (int i = 1; i < N; ++i) {
                float t = (float(i) + noise - 0.5) / float(N) - 0.5;
                sum += texture(sceneColor, inUV + velocity * t).rgb;
            }
            hdr = sum / float(N);
        }
    }

    // depth of field: circle of confusion from the distance to the focus plane (auto-focus: screen centre)
    if (fd.camera.y > 0.0) {
        float focus = fd.camera.x;
        if (focus <= 0.0) {
            // auto-focus: median of 5 taps around the centre (a blade of grass or a mote does not grab it),
            // never closer than 4 m (a hand-held eye-level view, not macro)
            float a = linearDistance(fd, vec2(0.5)), b = linearDistance(fd, vec2(0.45, 0.5)),
                  c = linearDistance(fd, vec2(0.55, 0.5)), d = linearDistance(fd, vec2(0.5, 0.44)),
                  e = linearDistance(fd, vec2(0.5, 0.56));
            float lo = min(min(a, b), min(c, d)), hi = max(max(a, b), max(c, d));
            float median = clamp(e, lo, hi); // median of 5 approximated: e clamped to the other four's range
            focus = clamp(median, 4.0, 5000.0);
        }
        // thin lens: CoC ~ aperture * focal length * |1 / z - 1 / focus| (18 px at 1080p for aperture 1, 1 / m)
        const float MAX_COC = 8.0;
        float scale = fd.camera.y * res.y / 1080.0 * 18.0;
        float z = linearDistance(fd, inUV);
        float coc = min(scale * abs(1.0 / z - 1.0 / focus), MAX_COC);
        if (coc > 0.6) {
            vec3 sum = vec3(0.0);
            float wsum = 0.0;
            const int TAPS = 24;
            for (int i = 0; i < TAPS; ++i) {
                float a = float(i) * 2.39996 + noise * 6.283;
                float r = sqrt((float(i) + 0.5) / float(TAPS)) * coc;
                vec2 uv = inUV + vec2(cos(a), sin(a)) * r / res;
                float zs = linearDistance(fd, uv);
                float cs = min(scale * abs(1.0 / zs - 1.0 / focus), MAX_COC);
                // a sample contributes where its own blur reaches this pixel (sharp foreground does not bleed)
                float w = smoothstep(r - 1.0, r + 0.5, zs < z ? cs : coc);
                sum += texture(sceneColor, uv).rgb * w;
                wsum += w;
            }
            hdr = mix(hdr, sum / max(wsum, 1e-4), smoothstep(0.6, 2.0, coc));
        }
    }

    // bloom: the eye's / lens' scattering of bright light, dreamily tinted: warm by day, strong and blue after sunset
    float dusk = 1.0 - smoothstep(-0.12, 0.05, pc.sunDir.y);
    // and by day more saturated than its source: colours melt into their surroundings (the luminance stays). Not after
    // sunset, where the colours of the scene would drown the blue
    vec3 glow = texture(bloom, inUV).rgb;

    // the sum of 5 levels: the picture itself, out of focus
    vec3 soft = max(glow * (1.0 / 5.0), vec3(0.0));
    glow = max(mix(vec3(dot(glow, vec3(0.2126, 0.7152, 0.0722))), glow, mix(BLOOM_SATURATION, 1.0, dusk)), vec3(0.0));
    glow *= mix(BLOOM_DAY, BLOOM_NIGHT, dusk) * pc.params.x;

    // sun on screen
    vec3 sunDir = normalize(pc.sunDir.xyz);
    vec4 clip = pc.viewProj * vec4(sunDir, 0.0);
    float flareStrength = pc.sunColor.w;
    if ((flareStrength > 0.0 || pc.params.y > 0.0) && clip.w > 0.0 && pc.sunDir.w > 0.0) {
        vec2 sunUV = clip.xy / clip.w * 0.5 + 0.5;
        // visibility: depth taps over (a bit more than) the disc; far plane = sky
        float visible = 0.0;
        const int TAPS = 16;
        for (int i = 0; i < TAPS; ++i) {
            float a = float(i) * 2.39996; // golden angle
            float r = sqrt((float(i) + 0.5) / float(TAPS)) * 0.009;
            vec2 uv = sunUV + vec2(cos(a) / aspect, sin(a)) * r;
            if (all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
                visible += 1.0 - clamp(textureLod(sceneColor, uv, 0.0).a, 0.0, 1.0);
            }
        }
        visible /= float(TAPS);
        // sun near / off the screen edge still glares a little; flare ghosts need it on screen
        float onScreen = 1.0 - smoothstep(0.45, 0.62, max(abs(sunUV.x - 0.5), abs(sunUV.y - 0.5)));
        vec3 sunLight = pc.sunColor.rgb * visible;

        vec2 d = (inUV - sunUV) * vec2(aspect, 1.0);
        float r = length(d);
        // glare (veiling glare + corona + starburst from the eyelashes / aperture blades)
        float angle = atan(d.y, d.x);
        float burst = pow(abs(cos(angle * 3.0)), 14.0) + 0.7 * pow(abs(cos(angle * 4.0 + 0.35)), 24.0) +
                      0.4 * pow(abs(cos(angle * 11.0 + 1.1)), 6.0) * (0.7 + 0.3 * sin(angle * 7.0 + 2.0));
        // scaled to the sun disc's radiance: a camera / eye scatters a fixed fraction of it
        float glare = 14.0 * exp(-r * 60.0) + 0.6 / (1.0 + pow(r / 0.07, 2.0)) + burst * 1.4 * exp(-r * 5.0);
        hdr += sunLight * glare * pc.params.y;

        if (flareStrength > 0.0) {
            // faint blurred ghosts on the line through the screen centre, rose to amber
            vec2 toCentre = vec2(0.5) - sunUV;
            vec3 flare = vec3(0.0);
            const float POS[6] = float[](0.45, 0.75, 1.05, 1.35, 1.7, 2.2);
            const float SIZE[6] = float[](0.03, 0.07, 0.025, 0.12, 0.05, 0.2);
            const vec3 TINT[6] = vec3[](vec3(1.0, 0.55, 0.30), vec3(1.0, 0.42, 0.38), vec3(0.95, 0.45, 0.55),
                                        vec3(1.0, 0.38, 0.32), vec3(1.0, 0.50, 0.28), vec3(0.85, 0.32, 0.38));
            for (int i = 0; i < 6; ++i) {
                vec2 g = (inUV - sunUV - toCentre * POS[i]) * vec2(aspect, 1.0);
                flare += ghost(g, SIZE[i]) * TINT[i] * (i == 5 ? 0.35 : 0.9);
            }
            flare *= 0.9;
            // warm haze around the sun
            flare += vec3(1.0, 0.45, 0.28) * 0.06 * exp(-r * 3.0);
            hdr += sunLight * flare * flareStrength * onScreen;
        }
    }

    // eye adaptation
    hdr *= state.exposure;
    // scotopic vision: at low adapted luminance colours fade toward a bluish grey (rods)
    if (pc.params.z > 0.0) {
        float scotopic = 1.0 - smoothstep(0.015, 0.08, state.adapted);
        float lum = dot(hdr, vec3(0.2126, 0.7152, 0.0722));
        hdr = mix(hdr, lum * vec3(0.62, 0.78, 1.0), scotopic * 0.75);
    }
    hdr += glow * state.exposure; // after the scotopic shift, which would grey the blue out
    soft *= state.exposure;

    // halation: light that went through a film and comes back from behind it, a thin red rim on the dark side of bright edges
    float rim = max(dot(soft - hdr, LUMA) - 0.10, 0.0);
    hdr += vec3(1.0, 0.32, 0.08) * rim * 0.6 * fd.dream.x * (1.0 - dusk);

    // colour grading (in place of a LUT): white balance, split toning (cool shadows, warm highlights); contrast and
    // saturation are part of the tone curve
    if (fd.look.z > 0.0) {
        float g = fd.look.z;
        hdr *= mix(vec3(1.0), vec3(1.03, 1.0, 0.96), g);
        float lum = dot(hdr, LUMA);
        float t = clamp(log2(max(lum, 1e-6) / 0.18) * 0.25 + 0.5, 0.0, 1.0);
        hdr *= mix(vec3(1.0), mix(vec3(0.97, 0.99, 1.04), vec3(1.03, 1.0, 0.96), t), g);
    }
    vec3 ldr = agx(hdr * TONE_EXPOSURE, fd.look.z);

    // Orton effect: the unfocused picture screened over the sharp one. Light melts, outlines stay
    if (fd.dream.x > 0.0) {
        vec3 veil = agx(soft * TONE_EXPOSURE, fd.look.z);
        ldr = 1.0 - (1.0 - ldr) * (1.0 - min(0.5 * fd.dream.x, 1.0) * veil * veil);
    }
    ldr = frosted(ldr, fd, inUV);

    // vignette (natural cos^4-like falloff), film grain (stronger in the mid tones), dither
    if (fd.look.x > 0.0) {
        vec2 q = (inUV - 0.5) * vec2(aspect, 1.0);
        ldr *= mix(1.0, pow(max(1.0 - dot(q, q) * 0.55, 0.0), 2.0), fd.look.x);
    }
    if (fd.look.y > 0.0) {
        float luma = dot(ldr, vec3(0.299, 0.587, 0.114));
        float grain = hash12(gl_FragCoord.xy * 1.37 + fract(pc.params.w * 13.1) * 311.0) +
                      hash12(gl_FragCoord.xy * 0.71 + fract(pc.params.w * 7.3) * 157.0) - 1.0;
        ldr += grain * fd.look.y * 0.045 * (1.0 - abs(luma - 0.5) * 1.4) * smoothstep(0.0, 0.05, luma); // black stays black
    }
    ldr += (hash12(gl_FragCoord.xy + fract(pc.params.w) * 117.0) - 0.5) / 255.0; // dither (no banding in the sky)
    outColor = vec4(clamp(ldr, 0.0, 1.0), 1.0);
}
