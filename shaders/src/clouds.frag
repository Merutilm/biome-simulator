#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Volumetric cumulus (clouds.glsl), quarter resolution, composited by taa.frag. Ray: camera -> min(scene depth,
// 60 km) clipped to the cloud slab; 28 steps with a per-pixel, per-frame jittered start (TAA resolves the noise).
// Lighting per sample: sun transmittance from a 4-step light march (shape only), dual-lobe Henyey-Greenstein phase,
// a multiple-scattering approximation (Wrenninge 2013: 3 octaves of attenuated extinction / phase), sky ambient
// brighter at the cloud top, then aerial perspective toward the horizon sky.
// Output: rgb in-scattered light, a transmittance.

#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform sampler2D sceneDepth;

#define SURFACE_BINDING 1
#include "clouds.glsl"

layout (location = 0) in vec2 inUV;
layout (location = 1) flat in mat4 inInvViewProj;
layout (location = 0) out vec4 outCloud;

const int STEPS = 28;
const int LIGHT_STEPS = 4;
const float MAX_DISTANCE = 60000.0;

float hg(float c, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * c, 1.5));
}

void main() {

    // the pass lies in front of the water surface
    if ((cameraFlags(scene) & (RENDER_NO_CLOUDS | CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) {
        outCloud = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    // sub-texel jitter of the quarter-resolution sample per frame: TAA reconstructs smooth cloud edges
    float frame = mod(floor(scene.cameraFrac.w * 60.0), 16.0);
    vec2 texel = 1.0 / vec2(textureSize(sceneDepth, 0)) * 4.0;
    vec2 uv = inUV + (vec2(fract(frame * 0.618034), fract(frame * 0.754878)) - 0.5) * texel;
    float depth = textureLod(sceneDepth, uv, 0.0).r;

    // no surface
    bool open = depth >= 0.999999;
    vec4 hp = inInvViewProj * vec4(uv * 2.0 - 1.0, open ? 0.5 : depth, 1.0);
    vec3 rel = hp.xyz / hp.w;
    float sceneDist = open ? 1e9 : length(rel);
    vec3 dir = normalize(rel);
    vec3 cam = cameraWorld(scene);
    // slab intersection
    float t0, t1;
    if (abs(dir.y) < 1e-4) {
        if (cam.y < CLOUD_BOTTOM || cam.y > CLOUD_TOP) { outCloud = vec4(0, 0, 0, 1); return; }
        t0 = 0.0;
        t1 = MAX_DISTANCE;
    } else {
        float a = (CLOUD_BOTTOM - cam.y) / dir.y, b = (CLOUD_TOP - cam.y) / dir.y;
        t0 = max(min(a, b), 0.0);
        t1 = max(a, b);
    }
    t1 = min(t1, min(sceneDist, MAX_DISTANCE));
    if (t1 <= t0) { outCloud = vec4(0, 0, 0, 1); return; }

    uint seed = uint(scene.cameraChunk.w);
    float time = scene.cameraFrac.w;
    vec3 sunDir = KEY_DIR; // moonlit clouds at night
    vec3 sun = KEY_COLOR;
    float c = dot(dir, sunDir);
    float phase = mix(hg(c, 0.75), hg(c, -0.25), 0.3);
    // ambient: the sky dome above the cloud tops, ground-bounced light under the bases
    // (by day the sun outshines them). After sunset they are all the light a cloud has: a cloud under an even sky is
    // almost as bright as that sky, not black
    SkyLight sky = SKY_LIGHT;
    float dark = 1.0 - daylight(sky.sunDir);
    vec3 dome = mix(skyColorNoDiscAt(vec3(0.0, 1.0, 0.0), sky, cam.y),
                    skyColorNoDiscAt(normalize(vec3(dir.x, 0.2, dir.z) + vec3(1e-4)), sky, cam.y), 0.5);
    vec3 skyTop = mix(SKY_AMBIENT * 1.1, dome, dark);
    vec3 skyBottom = mix(SKY_AMBIENT * 0.55, dome * 0.7, dark);

    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * mod(floor(time * 60.0), 64.0),
                                                vec2(0.06711056, 0.00583715))));
    float span = t1 - t0;
    // longer steps far away (the slab is crossed at grazing angles near the horizon)
    int steps = STEPS;
    float dt = span / float(steps);
    vec3 scatter = vec3(0.0);
    float transmittance = 1.0;
    float coverage = cloudCoverage(cam.xz + dir.xz * (t0 + 0.5 * span), time, seed);
    float firstHit = -1.0;
    for (int i = 0; i < steps; ++i) {
        float t = t0 + (float(i) + jitter) * dt;
        vec3 p = cam + dir * t;
        // coverage changes slowly: refresh it every 7 steps
        if (i % 7 == 6) coverage = cloudCoverage(p.xz, time, seed);
        float d = cloudDensity(p, time, seed, coverage, 2);
        if (d <= 0.0) continue;
        if (firstHit < 0.0) firstHit = t;
        float sigma = d * CLOUD_EXTINCTION;
        // light march toward the sun (shape only)
        float tau = 0.0;
        if (sunDir.y > -0.05) {
            float ls = min(220.0, (CLOUD_TOP - p.y) / max(sunDir.y, 0.05) / float(LIGHT_STEPS));
            for (int j = 0; j < LIGHT_STEPS; ++j) {
                tau += cloudDensity(p + sunDir * ls * (float(j) + 0.5), time, seed, coverage, 1) * ls * CLOUD_EXTINCTION;
            }
        }
        // multiple scattering octaves: extinction a^n, phase contrast c^n, contribution b^n
        vec3 light = vec3(0.0);
        float ea = 1.0, eb = 1.0, ec = 1.0;
        for (int o = 0; o < 3; ++o) {
            float ph = mix(1.0 / (4.0 * PI), phase, ec);
            light += eb * sun * exp(-tau * ea) * ph;
            ea *= 0.25;
            eb *= 0.5;
            ec *= 0.5;
        }
        float h = clamp((p.y - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM), 0.0, 1.0);
        vec3 ambient = mix(skyBottom, skyTop, h);
        // sun term: phase-weighted, x 4 pi x cloud albedo ~0.8 (Lambert-white units of the scene)
        vec3 luminance = (light * 9.0 + ambient) * sigma;
        // energy-conserving integration (Hillaire 2015)
        float stepT = exp(-sigma * dt);
        scatter += transmittance * (luminance - luminance * stepT) / max(sigma, 1e-6);
        transmittance *= stepT;
        if (transmittance < 0.01) break;
    }
    // aerial perspective: distant clouds fade into the horizon sky
    if (firstHit > 0.0) {
        // the air in front of the cloud: its own transmittance and in-scattering (covering the cloud's opacity)
        vec3 inscatter = applyFog(vec3(0.0), dir * firstHit, SKY_LIGHT, 1e9, cam.y);
        vec3 airT = applyFog(vec3(1.0), dir * firstHit, SKY_LIGHT, 1e9, cam.y) - inscatter;

        // applyFog knows the sun only: at night the glow of the sky fills the air instead
        inscatter += skyColorNoDiscAt(dir, sky, cam.y) * (1.0 - airT) * nightFactor(sky.sunDir);
        scatter = scatter * airT + inscatter * (1.0 - transmittance);
    }
    outCloud = vec4(scatter, transmittance);
}
