#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
//
// Floating dust / pollen motes around the camera: PARTICLES world-anchored points wrapped into a BOX-sized cube that
// follows the camera, drifting slowly. Each mote is lit only where the sun reaches it (one TLAS ray per mote), with
// strong forward scattering: they sparkle inside light shafts and when looking toward the sun, and vanish in shade.
// Denser in forests and humid air. Drawn as small additive screen-aligned quads (>= ~1.5 px, energy conserved).

// Instance 1: precipitation (rain streaks / snow flakes) in a box around the camera while it rains or snows there
// (clouds.glsl precipitation), hidden under cover (one upward TLAS ray: canopies, overhangs, caves).

#include "scene_common.glsl"
#include "density.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 0) uniform accelerationStructureEXT tlas;

#include "clouds.glsl"
#include "climate.glsl"

layout (location = 0) out vec2 outCorner;
layout (location = 1) out vec3 outColor;

const uint PARTICLES = 6144u; // GPCParticles::PARTICLES
const float BOX = 18.0;
const float WORLD_RADIUS = 0.004; // m
const float MIN_NDC = 2.0 * 1.4 / 1440.0;

uint hashU(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

vec3 hash3(uint i) {
    uint a = hashU(i), b = hashU(a ^ 0x68E31DA4u), c = hashU(b ^ 0xB5297A4Du);
    return vec3(float(a >> 8), float(b >> 8), float(c >> 8)) / 16777216.0;
}

const uint PRECIP_PARTICLES = 12288u; // GPCParticles::PRECIP_PARTICLES
const float PRECIP_BOX = 26.0;

void precipitationParticle(uint id, vec2 corner) {
    if ((cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) return;
    vec3 cam = cameraWorld(scene);
    uint seed = uint(scene.cameraChunk.w);
    float t = scene.cameraFrac.w;
    float amount = precipitation(cam.xz, t, seed);
    vec3 h = hash3(id ^ 0x2545F491u);
    if (h.z > amount) return;
    bool snow = climateTemperatureSea(cam.xz, seed) - 0.0065 * max(cam.y, 0.0) < 0.5;
    float speed = snow ? 1.1 : 8.5;
    vec3 wind = vec3(2.2, 0.0, 1.0); // along the cloud drift
    vec3 vel = vec3(wind.x, -speed, wind.z);
    vec3 sway = snow ? vec3(sin(t * 1.3 + h.x * 40.0), 0.0, cos(t * 1.1 + h.y * 40.0)) * 0.35 : vec3(0.0);
    vec3 camChunkMod = mod(vec3(scene.cameraChunk.xyz) * 64.0, PRECIP_BOX);
    vec3 rel = mod(h * PRECIP_BOX + vel * t + sway - camChunkMod - scene.cameraFrac.xyz + PRECIP_BOX * 0.5, PRECIP_BOX) -
               PRECIP_BOX * 0.5;
    float d = length(rel);
    float fade = smoothstep(PRECIP_BOX * 0.5, PRECIP_BOX * 0.3, d) * smoothstep(0.3, 1.2, d);
    if (fade <= 0.0) return;
    // under cover: no rain
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                          rel + scene.cameraFrac.xyz, 0.0, normalize(-vel), 300.0);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT) return;

    vec3 light = SKY_AMBIENT + KEY_COLOR * 0.25;
    vec4 c0 = scene.viewProj * vec4(rel, 1.0);
    // rain: a streak over the exposure time (1/60 s); snow: a round flake
    vec4 c1 = scene.viewProj * vec4(rel - vel * (snow ? 0.0 : 0.022), 1.0);
    if (c0.w <= 0.1 || c1.w <= 0.1) return;
    float aspect = abs(scene.viewProj[1][1] / scene.viewProj[0][0]);
    vec2 n0 = c0.xy / c0.w, n1 = c1.xy / c1.w;
    float radius = snow ? 0.006 : 0.0009;
    float trueNdc = radius * abs(scene.viewProj[1][1]) / c0.w * 2.0;
    float width = max(trueNdc, MIN_NDC * (snow ? 1.0 : 0.7));
    vec2 along = n1 - n0;
    vec2 axis = length(along * vec2(aspect, 1.0)) > 1e-5 ? normalize(along * vec2(aspect, 1.0)) : vec2(0.0, 1.0);
    vec2 side = vec2(-axis.y, axis.x);
    vec2 centre = 0.5 * (n0 + n1);
    vec2 half_ = along * 0.5;
    vec2 ndc = centre + half_ * corner.y + vec2(side.x / aspect, side.y) * width * corner.x;
    float coverageRatio = (trueNdc * trueNdc) / (width * width);
    outCorner = snow ? corner : vec2(corner.x, 0.0);
    outColor = light * fade * (snow ? 1.4 * coverageRatio + 0.25 : 0.10) * (0.6 + 0.8 * h.x);
    gl_Position = vec4(ndc * c0.w, c0.z, c0.w);
}

void main() {
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    uint id = uint(gl_VertexIndex) / 6u;
    vec2 corner = CORNERS[gl_VertexIndex % 6];
    outCorner = corner;
    outColor = vec3(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // culled unless lit
    if (gl_InstanceIndex == 1) {
        precipitationParticle(id, corner);
        return;
    }

    vec3 sunDir = normalize(scene.sunDir.xyz);
    if (scene.sunDir.w <= 0.0 || (cameraFlags(scene) & (CAMERA_IN_ROCK | CAMERA_IN_WATER)) != 0u) return;
    float t = scene.cameraFrac.w;
    vec3 h = hash3(id);
    vec3 drift = vec3(sin(t * 0.13 + float(id) * 1.7), 0.6 * sin(t * 0.09 + float(id) * 2.3) - 0.02 * t,
                      cos(t * 0.11 + float(id) * 0.7)) * 0.7 + vec3(0.8, 0.0, 0.6) * t * 0.12;
    // wrap around the camera in its chunk frame (small numbers): world-stable motes, always around the viewer
    vec3 camChunkMod = mod(vec3(scene.cameraChunk.xyz) * 64.0, BOX);
    vec3 rel = mod(h * BOX + drift - camChunkMod - scene.cameraFrac.xyz + BOX * 0.5, BOX) - BOX * 0.5;
    float d = length(rel);
    float fade = smoothstep(BOX * 0.5, BOX * 0.32, d) * smoothstep(0.25, 0.9, d);
    if (fade <= 0.0) return;

    vec3 cam = cameraWorld(scene);
    uint seed = uint(scene.cameraChunk.w);
    float mountain;
    float base = baseHeight(cam.xz, seed, mountain);
    BiomeSample bs = biomeSample(cam.xz, base, 1.0, seed);
    float abundance = 0.15 + 0.85 * mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) * (0.5 + bs.humidity);
    if (hash3(id ^ 0x5bd1e995u).x > abundance) return;

    // sun reaching the mote
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                          rel + scene.cameraFrac.xyz, 0.0, sunDir, 40000.0);
    while (rayQueryProceedEXT(query)) {
    }
    float lit = rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT ? 1.0 : 0.04;
    float mu = dot(normalize(rel), sunDir);
    float g = 0.8, g2 = g * g;
    float phase = (1.0 - g2) / (4.0 * PI * pow(1.0 + g2 - 2.0 * g * mu, 1.5));
    vec3 radiance = SUN_COLOR * scene.sunDir.w * lit * phase * 18.0 + SKY_AMBIENT * 0.4;

    vec4 clip = scene.viewProj * vec4(rel, 1.0);
    if (clip.w <= 0.05) return;
    float trueNdc = WORLD_RADIUS * abs(scene.viewProj[1][1]) / clip.w * 2.0;
    float ndc = max(trueNdc, MIN_NDC);
    float energy = (trueNdc * trueNdc) / (ndc * ndc); // a larger quad than the mote: spread its light
    outColor = radiance * fade * energy * (0.6 + 0.8 * h.y);
    float aspect = abs(scene.viewProj[1][1] / scene.viewProj[0][0]);
    gl_Position = clip + vec4(corner.x * ndc / aspect, corner.y * ndc, 0.0, 0.0) * clip.w;
}
