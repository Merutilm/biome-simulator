#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Light shafts ("god rays"): single scattering of sunlight in a thin exponential height fog (and a faint cave haze),
// marched from the camera to the scene depth. Each step asks the TLAS whether the sun is visible, so shadowed air
// stays dark and sunlit air between shadows forms the shafts. Quarter resolution, 12 steps with per-pixel jitter
// (interleaved gradient noise); the present pass blurs and upsamples. Temporal accumulation comes with DLSS (M9).
// The same steps tell how much of the air in front of a surface is in shadow: that share of the sun's halo is taken out
// of the analytic fog, also with the shafts turned off.
// Output (quarter resolution): rgb = in-scattered sun light minus that halo, a = transmittance of the forest air
// and of the blizzard on the snowfields at night, which is the same with the shafts turned off.

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"
#include "underwater.glsl"
#include "quarter_depth.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define SURFACE_BINDING 2
#include "clouds.glsl"
layout (set = 0, binding = 0) uniform sampler2D sceneDepth;
layout (set = 0, binding = 1) uniform accelerationStructureEXT tlas;

layout (location = 0) in vec2 inUV;
layout (location = 1) flat in mat4 inInvViewProj;
layout (location = 5) flat in float inForest; // forest air strength (volumetric.vert)
layout (location = 6) flat in float inBlizzard; // 0 .. 1 (volumetric.vert)
layout (location = 7) flat in float inRainbow; // 0 .. 1 (volumetric.vert)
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
const float BLIZZARD_HEIGHT = 120.0; // its scale height above the ground (m)
const float G = 0.65;

float interleavedGradientNoise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float phaseHG(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * cosTheta, 1.5));
}

/** Shafts of sunlight under the waves: the same net of light as on the seabed, seen along the way to the surface or the ground. */
vec3 waterShafts(vec3 dir, float len, vec3 cam, vec3 sunDir, float jitter) {
    const int STEPS = 14;
    const float REACH = 45.0;
    if (dir.y > 0.0) len = min(len, max(SEA_LEVEL - cam.y, 0.0) / dir.y);
    len = min(len, REACH);
    float dt = len / float(STEPS);
    vec2 along = sunDir.xz / 1.33;
    along /= sqrt(max(1.0 - dot(along, along), 0.2));
    vec3 sum = vec3(0.0);
    for (int i = 0; i < STEPS; ++i) {
        float t = (float(i) + jitter) * dt;
        vec3 x = cam + dir * t;
        float depth = max(SEA_LEVEL - x.y, 0.0);
        // wider bundles than on the ground: the thin lines blur on the way down
        float rays = waterRays((x.xz + along * depth) * 0.45, scene.cameraFrac.w * 0.6);
        sum += max(rays - 0.45, 0.0) * exp(-depth / 18.0) * waterAbsorption(depth) * exp(-t / vec3(9.0, 32.0, 45.0)) * dt;
    }
    float phase = 0.35 + 0.65 * phaseHG(dot(dir, normalize(vec3(sunDir.x / 1.33, sunDir.y, sunDir.z / 1.33))), 0.6) * 4.0;
    return SUN_COLOR * scene.sunDir.w * smoothstep(0.0, 0.25, sunDir.y) * sum * phase * 0.0045;
}

/**
 * Rainbow in the rain 2.5 km away, in front of what lies dist m along dir: the bow 42 degrees around the point opposite the
 * sun with red outside, and the faint second one at 51 degrees with red inside.
 */
vec3 rainbow(vec3 dir, float dist, vec3 cam, vec3 sunDir) {
    const float RAIN_DISTANCE = 2500.0;
    float angle = degrees(acos(clamp(-dot(dir, sunDir), -1.0, 1.0)));
    if (inRainbow == 0.0 || angle < 36.0 || angle > 56.0) return vec3(0.0);
    vec3 first = (angle - vec3(42.2, 41.4, 40.6)) / 0.65, second = (angle - vec3(50.4, 51.7, 53.0)) / 1.1;
    vec3 bow = exp(-first * first) + 0.3 * exp(-second * second);
    bow += 0.10 * smoothstep(41.5, 40.0, angle); // the sky inside the first bow is brighter
    vec2 at = cam.xz + normalize(dir.xz + vec2(1e-5)) * RAIN_DISTANCE;
    float rain = rainAt(at).y;
    return SUN_COLOR * scene.sunDir.w * bow * rain * inRainbow * (1.0 - exp(-dist / RAIN_DISTANCE)) * 0.12;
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
    float strength = shaftStrength(scene);
    bool debugVisibility = strength < 0.0;
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        outScatter = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    float depth = quarterDepth(sceneDepth, inUV);
    vec4 hp = inInvViewProj * vec4(inUV * 2.0 - 1.0, depth, 1.0);
    vec3 rel = hp.xyz / hp.w;
    float dist = length(rel);
    vec3 dir = rel / max(dist, 1e-4);
    bool surface = depth < 0.999999;

    // the air ends at the sea. The depth is that of its bed, whose edges would be seen in the haze over the water
    vec3 cam = cameraWorld(scene);
    float toSea = dir.y < 0.0 && cam.y > SEA_LEVEL ? (cam.y - SEA_LEVEL) / -dir.y : 1e9;
    if (toSea < dist) {
        vec2 at = cam.xz + dir.xz * toSea;
        if (surfaceHeight(at, surfaceLevel(at)) < SEA_LEVEL) {
            dist = toSea;
            rel = dir * dist;
            surface = true;
        }
    }
    float len = min(dist, MAX_DISTANCE);
    if ((cameraFlags(scene) & CAMERA_IN_WATER) != 0u) {
        float jitter = interleavedGradientNoise(gl_FragCoord.xy + 5.588238 * mod(floor(scene.cameraFrac.w * 60.0), 64.0));
        outScatter = vec4(waterShafts(dir, dist, cameraWorld(scene), sunDir, jitter) * max(strength, 0.0) * step(waterMud(scene), 0.0), 1.0);
        return;
    }
    // the halo matters toward the sun only, in front of surfaces (the sky keeps its own), and not in cave air
    float haloWeight = surface ? smoothstep(0.5, 0.8, dot(dir, sunDir)) * smoothstep(-0.18, 0.0, sunDir.y) *
                                         (1.0 - smoothstep(4.0, 20.0, scene.params.y)) : 0.0;

    // under the deck of a storm no sun reaches the air
    float clearSky = 1.0 - skyLight(scene).overcast;
    haloWeight *= clearSky;
    vec3 bow = rainbow(dir, dist, cameraWorld(scene), sunDir);
    if (strength == 0.0 && haloWeight == 0.0 && inBlizzard == 0.0) {
        outScatter = vec4(bow, 1.0);
        return;
    }

    float jitter = interleavedGradientNoise(gl_FragCoord.xy + 5.588238 * mod(floor(scene.cameraFrac.w * 60.0), 64.0));
    float phase = mix(1.0 / (4.0 * PI), phaseHG(dot(dir, sunDir), G), 0.8);
    vec3 ambient = SKY_AMBIENT;
    bool sunUp = scene.sunDir.w > 0.0 && clearSky > 0.0;

    vec3 sunScatter = vec3(0.0);
    vec3 ambientScatter = vec3(0.0);
    float opticalDepth = 0.0;
    float forestDepth = 0.0;
    float blizzardDepth = 0.0;
    float blizzardGlow = 0.0;
    float visibleSteps = 0.0;
    float shadowedLength = 0.0;
    int total = NEAR_STEPS + FAR_STEPS;
    float nearDistance = mix(NEAR_DISTANCE, 30.0, inBlizzard); // the driven snow hides what lies further away
    float nearLen = min(len, nearDistance);
    for (int i = 0; i < total; ++i) {
        float t, dt;
        if (i < NEAR_STEPS) {
            dt = nearLen / float(NEAR_STEPS);
            t = (float(i) + jitter) * dt;
        } else {
            if (len <= nearDistance) break;
            float u0 = float(i - NEAR_STEPS) / float(FAR_STEPS), u1 = float(i - NEAR_STEPS + 1) / float(FAR_STEPS);
            float span = len - nearDistance;
            t = nearDistance + span * pow((float(i - NEAR_STEPS) + jitter) / float(FAR_STEPS), 2.0);
            dt = span * (u1 * u1 - u0 * u0);
        }
        vec3 x = dir * t;
        float y = cam.y + x.y;
        float below = surfaceAt(cam.xz + x.xz).height - y;
        float sigmaAir = mix(FOG_DENSITY * exp(-max(y - SEA_LEVEL, 0.0) / FOG_HEIGHT), CAVE_DENSITY, smoothstep(2.0, 8.0, below));
        float sigmaForest = FOREST_DENSITY * inForest * exp(-max(-below, 0.0) / FOREST_HEIGHT) *
                            (1.0 - smoothstep(150.0, 320.0, t)) * (1.0 - smoothstep(2.0, 8.0, below));
        if (inBlizzard > 0.0) { // gusts: thicker and thinner sheets of snow racing by
            float gust = max(1.0 + 1.3 * gradientNoise((cam + x - BLIZZARD_WIND * scene.cameraFrac.w) / vec3(7.0, 1.4, 3.5), 150u), 0.1);
            float d = BLIZZARD_DENSITY * inBlizzard * gust *
                      exp(-max(-below, 0.0) / BLIZZARD_HEIGHT) * (1.0 - smoothstep(2.0, 8.0, below)) * dt;
            blizzardGlow += exp(-blizzardDepth) * (1.0 - exp(-d)) * mix(1.0, gust, 0.7); // the thick sheets are the bright ones
            blizzardDepth += d;
        }
        float sigma = sigmaAir + sigmaForest;
        float transmittance = exp(-opticalDepth);
        ambientScatter += sigmaForest * transmittance * dt;
        if ((sunUp || haloWeight > 0.0) && sunVisible(x + scene.cameraFrac.xyz, sunDir)) {
            sunScatter += vec3(sigma * transmittance * dt);
            visibleSteps += 1.0;
        } else {
            shadowedLength += dt;
        }
        opticalDepth += sigma * dt;
        forestDepth += sigmaForest * dt;
    }
    if (debugVisibility) {
        outScatter = vec4(vec3(visibleSteps / float(total)) * -strength, 1.0);
        return;
    }
    vec3 light = SUN_COLOR * scene.sunDir.w * phase * sunScatter * strength * clearSky * 0.6 +
                 (strength == 0.0 ? vec3(0.0) : ambient * ambientScatter * 0.5);
    if (haloWeight > 0.0) {
        light -= sunHalo(rel, sunDir, sightRange(scene), cam.y) * haloWeight * shadowedLength / max(len, 1e-3);
    }
    // alpha: transmittance of the forest air (the thin height fog is analytic in the surface shaders)
    float transmittance = strength == 0.0 ? 1.0 : exp(-forestDepth);
    if (blizzardDepth > 0.0) { // as bright as the sky at the horizon, but greyish white
        float clear = exp(-min(blizzardDepth, BLIZZARD_MAX_DEPTH));
        vec3 snow = skyColorNoDiscAt(normalize(vec3(dir.x, 0.05, dir.z) + vec3(1e-4)), skyLight(scene), cam.y);
        snow = dot(snow, vec3(0.2126, 0.7152, 0.0722)) * vec3(1.06, 1.0, 0.94); // warm: the night vision and the bloom turn it blue
        light = light * clear + snow * blizzardGlow;
        transmittance *= clear;
    }
    outScatter = vec4(light + bow, transmittance);
}
