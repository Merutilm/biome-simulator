#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// Light shafts ("god rays"): single scattering of sunlight in a thin exponential height fog (and a faint cave haze),
// marched from the camera to the scene depth. Each step asks the TLAS whether the sun is visible, so shadowed air
// stays dark and sunlit air between shadows forms the shafts. Quarter resolution, 12 steps with per-pixel jitter
// (interleaved gradient noise); the present pass blurs and upsamples. Temporal accumulation comes with DLSS (M9).
// Output (quarter resolution): rgb = in-scattered sun light (added to the scene), a = 1 (extinction stays in the analytic fog).

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform sampler2D sceneDepth;
layout (set = 0, binding = 1) uniform accelerationStructureEXT tlas;

layout (location = 0) in vec2 inUV;
layout (location = 1) flat in mat4 inInvViewProj;
layout (location = 0) out vec4 outScatter;

const int NEAR_STEPS = 6;           // 0 .. NEAR_DISTANCE: forest air, shafts between trunks and through the canopy
const int FAR_STEPS = 5;            // NEAR_DISTANCE .. MAX_DISTANCE: crepuscular rays behind ridges
const float NEAR_DISTANCE = 70.0;
const float MAX_DISTANCE = 6000.0;
const float FOG_DENSITY = 5e-5;     // thin height fog (1/m) at sea level
const float FOG_HEIGHT = 450.0;
const float CAVE_DENSITY = 9e-4;    // dusty cave air
const float FOREST_DENSITY = 0.55e-3; // forest air (moist, dusty) near the ground, x tree cover
const float FOREST_HEIGHT = 14.0;   // its scale height above the ground (m)
const float G = 0.65;

float interleavedGradientNoise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float phaseHG(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5));
}

bool sunVisible(vec3 tlasPos, vec3 sunDir) {
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF, tlasPos, 0.0,
                          sunDir, 40000.0);
    while (rayQueryProceedEXT(query)) {
    }
    return rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT;
}

void main() {
    vec3 sunDir = normalize(scene.sunDir.xyz);
    float strength = scene.params.w;
    bool debugVisibility = strength < 0.0;
    if (strength == 0.0 || (cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) {
        outScatter = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float depth = textureLod(sceneDepth, inUV, 0.0).r;
    vec4 hp = inInvViewProj * vec4(inUV * 2.0 - 1.0, depth, 1.0);
    vec3 rel = hp.xyz / hp.w;
    float dist = length(rel);
    vec3 dir = rel / max(dist, 1e-4);
    float len = min(dist, MAX_DISTANCE);

    vec3 cam = cameraWorld(scene);
    uint seed = uint(scene.cameraChunk.w);
    // forest air around the camera: tree cover of the camera's biomes (forests are kilometres wide)
    float camMountain;
    float camBase = baseHeight(cam.xz, seed, camMountain);
    BiomeSample bs = biomeSample(cam.xz, camBase, 1.0, seed);
    float forest = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) * (0.6 + 0.6 * bs.humidity);
    float jitter = interleavedGradientNoise(gl_FragCoord.xy + 5.588238 * mod(floor(scene.cameraFrac.w * 60.0), 64.0));
    float phase = mix(1.0 / (4.0 * PI), phaseHG(dot(dir, sunDir), G), 0.8);
    vec3 ambient = SKY_AMBIENT;
    bool sunUp = scene.sunDir.w > 0.0;

    vec3 sunScatter = vec3(0.0);
    vec3 ambientScatter = vec3(0.0);
    float opticalDepth = 0.0;
    float forestDepth = 0.0;
    float visibleSteps = 0.0;
    int total = NEAR_STEPS + FAR_STEPS;
    float nearLen = min(len, NEAR_DISTANCE);
    for (int i = 0; i < total; ++i) {
        float t, dt;
        if (i < NEAR_STEPS) {
            dt = nearLen / float(NEAR_STEPS);
            t = (float(i) + jitter) * dt;
        } else {
            if (len <= NEAR_DISTANCE) break;
            float u0 = float(i - NEAR_STEPS) / float(FAR_STEPS), u1 = float(i - NEAR_STEPS + 1) / float(FAR_STEPS);
            float span = len - NEAR_DISTANCE;
            t = NEAR_DISTANCE + span * pow((float(i - NEAR_STEPS) + jitter) / float(FAR_STEPS), 2.0);
            dt = span * (u1 * u1 - u0 * u0);
        }
        vec3 x = dir * t;
        float y = cam.y + x.y;
        float mountain;
        float ground = baseHeight(cam.xz + x.xz, seed, mountain);
        float below = ground - y;
        float sigmaAir = mix(FOG_DENSITY * exp(-max(y - SEA_LEVEL, 0.0) / FOG_HEIGHT), CAVE_DENSITY, smoothstep(2.0, 8.0, below));
        float sigmaForest = FOREST_DENSITY * forest * exp(-max(-below, 0.0) / FOREST_HEIGHT) *
                            (1.0 - smoothstep(150.0, 320.0, t)) * (1.0 - smoothstep(2.0, 8.0, below));
        float sigma = sigmaAir + sigmaForest;
        float transmittance = exp(-opticalDepth);
        ambientScatter += sigmaForest * transmittance * dt;
        if (sunUp && sunVisible(x + scene.cameraFrac.xyz, sunDir)) {
            sunScatter += vec3(sigma * transmittance * dt);
            visibleSteps += 1.0;
        }
        opticalDepth += sigma * dt;
        forestDepth += sigmaForest * dt;
    }
    if (debugVisibility) {
        outScatter = vec4(vec3(visibleSteps / float(total)) * -strength, 1.0);
        return;
    }
    vec3 light = SUN_COLOR * scene.sunDir.w * phase * sunScatter * strength * 0.6 + ambient * ambientScatter * 0.5;
    // alpha: transmittance of the forest air (the thin height fog is analytic in the surface shaders)
    outScatter = vec4(light, exp(-forestDepth));
}
