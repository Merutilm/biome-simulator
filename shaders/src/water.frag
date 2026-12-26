#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_shader_explicit_arithmetic_types_int16 : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Sea surface: Gerstner normal (vertex) + fine noise ripples, Schlick Fresnel (F0 = 0.02), sun glint, and ray-traced
// reflections: the reflected ray is tested against the terrain TLAS; a hit is shaded like the terrain itself
// (interpolated triangle normal from the vertex / index pools, sun shadow ray included), a miss shows the sky.

#include "terrain_common.glsl"
#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Vertices { PackedVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Indices { uint16_t indices[]; };
layout (std430, set = 0, binding = 2) readonly buffer Chunks { ChunkEntry chunks[]; };
layout (set = 0, binding = 3) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 4
#define GI_BINDING 6
#define SURFACE_BINDING 7

#include "terrain_shading.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inWorldPos;
layout (location = 2) in vec3 inNormal;
layout (location = 3) in float inWaveFade;
layout (location = 4) in float inSwamp;
layout (location = 5) in float inRiver;
layout (location = 0) out vec4 outColor;

const float REFLECTION_DISTANCE = 6000.0;

// reflected radiance along r from the water point (camera-relative position rel)
vec3 reflectedRadiance(vec3 rel, vec3 r, SkyLight sky) {
    vec3 origin = rel + scene.cameraFrac.xyz + vec3(0.0, 0.05, 0.0);
    rayQueryEXT query;
    rayQueryInitializeEXT(query, tlas, gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.0, r, REFLECTION_DISTANCE);
    while (rayQueryProceedEXT(query)) {
    }
    if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionTriangleEXT) {
        return skyColor(r, sky) + nightSky(r, sky, 0.0, scene.cameraFrac.w); // moon / stars on still water
    }
    float t = rayQueryGetIntersectionTEXT(query, true);
    uint slot = uint(rayQueryGetIntersectionInstanceCustomIndexEXT(query, true));
    if (slot >= VEGETATION_INSTANCE_BIT) {
        // trees: flat foliage tone, lit by the sun if the hit faces it (no vegetation buffers bound here)
        vec3 hitRel = rel + r * t;
        vec3 foliage = ((slot & ROCK_INSTANCE_BIT) != 0u ? vec3(0.20, 0.19, 0.17) : vec3(0.05, 0.10, 0.03)) * (SUN_COLOR * scene.sunDir.w * 0.5 + SKY_AMBIENT);
        return sceneFog(foliage, r * (length(rel) + t), scene);
    }
    uint primitive = uint(rayQueryGetIntersectionPrimitiveIndexEXT(query, true));
    vec2 bary = rayQueryGetIntersectionBarycentricsEXT(query, true);
    uvec4 mesh = chunks[slot].mesh;
    uint base = (mesh.y + primitive) * 3u;
    vec3 n0 = decodeNormal(vertices[mesh.x + uint(indices[base])].normalOct);
    vec3 n1 = decodeNormal(vertices[mesh.x + uint(indices[base + 1u])].normalOct);
    vec3 n2 = decodeNormal(vertices[mesh.x + uint(indices[base + 2u])].normalOct);
    vec3 n = normalize(n0 * (1.0 - bary.x - bary.y) + n1 * bary.x + n2 * bary.y);

    vec3 hitRel = rel + r * t;
    bool final;
    vec3 color = shadeTerrain(hitRel, n, final);
    // fog over the whole optical path (camera -> water -> hit), seen along the reflected direction
    return sceneFog(color, r * (length(rel) + t), scene);
}

// Ice: inland water freezes below -2 degC (air temperature at the water level), the sea below -7 degC as floes
// broken by leads of open water. Matte white-blue with pressure cracks and wind-blown snow, a faint clear-coat
// reflection; lit like the ground (RT sun shadow, cloud shadow, GI ambient).
vec3 shadeIce(vec3 p, vec3 rel, vec3 sunDir, float snow) {
    float crack = 1.0 - smoothstep(0.0, 0.035, abs(gradientNoise(vec3(p.xz * 0.07, 3.1), 83u)));
    crack = max(crack, 0.6 * (1.0 - smoothstep(0.0, 0.025, abs(gradientNoise(vec3(p.xz * 0.23, 4.1), 84u)))));
    float clear = smoothstep(0.1, 0.6, gradientNoise(vec3(p.xz * 0.012, 5.1), 85u)); // black (clear) ice patches
    vec3 albedo = mix(vec3(0.55, 0.68, 0.78), vec3(0.20, 0.30, 0.36), clear * (1.0 - snow));
    albedo = mix(albedo, vec3(0.88, 0.91, 0.94), snow);
    albedo *= 1.0 - 0.35 * crack * (1.0 - snow);
    vec3 n = vec3(0.0, 1.0, 0.0);
    vec3 keyDir = KEY_DIR;
    float sun = KEY_ON ? max(keyDir.y, 0.0) * sunVisibility(rel, n, keyDir) * cloudShadow(p, keyDir) : 0.0;
    vec3 lit = albedo * (KEY_COLOR * sun + ambientIrradiance(rel, n, n, 0.0));
    vec3 v = normalize(-rel);
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(v.y, 0.0), 5.0);
    vec3 r = reflect(-v, n);
    lit = mix(lit, skyColor(r, SKY_LIGHT), fresnel * (1.0 - snow) * 0.5);
    float sparkle = pow(max(dot(normalize(v + sunDir), n), 0.0), 400.0) * 8.0 * (1.0 - snow) * sun;
    return lit + SUN_COLOR * sparkle + headlampLight(rel, rel, n, n, v, albedo, 0.4, vec3(0.02));
}

void main() {
    bool inland = inSwamp >= 0.0;
    bool swamp = inland && inSwamp >= 0.5;
    bool river = inland && !swamp;
    if (river && inRiver < 0.5) discard; // coarse far grid cells: water ends halfway to a dry vertex
    vec3 p = inWorldPos;
    float t = scene.cameraFrac.w;
    SkyLight sky = SKY_LIGHT;
    vec3 sunDir = sky.sunDir;
    SurfaceSample column = surfaceAt(p.xz);
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    {
        float airT = column.temperature - 0.0065 * max(p.y, 0.0);
        float floes = inland ? 1.0 : smoothstep(0.05, 0.25, gradientNoise(vec3(p.xz * 0.004, 6.1), 86u) +
                                                             0.35 * gradientNoise(vec3(p.xz * 0.03, 7.1), 87u) +
                                                             0.12 * (-7.0 - airT));
        bool frozen = airT < (inland ? -2.0 : -7.0) && floes > 0.5;
        if (frozen && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u) {
            float snow = smoothstep(-0.2, 0.5, gradientNoise(vec3(p.xz * 0.02, 8.1), 88u) + 0.05 * (-airT - 2.0));
            outColor = vec4(sceneFog(shadeIce(p, inRelPos, sunDir, snow), inRelPos, scene), 1.0);
            return;
        }
    }

    // fine ripples on top of the Gerstner swell, fading with distance (no filtering: avoids horizon sparkle)
    float e = 0.15;
    vec3 q = vec3(p.xz * 0.35, t * 0.6);
    float hx = gradientNoise(q + vec3(e, 0, 0), 77u) - gradientNoise(q - vec3(e, 0, 0), 77u);
    float hz = gradientNoise(q + vec3(0, e, 0), 77u) - gradientNoise(q - vec3(0, e, 0), 77u);
    // still swamp water, calm lakes, rivers in between (the sea has the Gerstner swell on top)
    float rippleFade = (1.0 - smoothstep(40.0, 250.0, length(inRelPos))) * (swamp ? 0.12 : river ? 0.45 : 1.0);
    // far away (no geometry waves): broad noise waves keep the surface from looking like glass
    vec3 qf = vec3(p.xz * 0.06, t * 0.15);
    float fx = gradientNoise(qf + vec3(e, 0, 0), 78u) - gradientNoise(qf - vec3(e, 0, 0), 78u);
    float fz = gradientNoise(qf + vec3(0, e, 0), 78u) - gradientNoise(qf - vec3(0, e, 0), 78u);
    float farFade = (1.0 - inWaveFade) * (1.0 - smoothstep(1500.0, 5000.0, length(inRelPos)));
    vec3 n = normalize(normalize(inNormal) + vec3(-hx, 0.0, -hz) * 0.12 * rippleFade + vec3(-fx, 0.0, -fz) * 0.18 * farFade);

    if (length(inRelPos) < 40.0 && (cameraFlags(scene) & CAMERA_IN_WATER) == 0u) {
        float rain = rainAt(p.xz).y * (1.0 - smoothstep(25.0, 40.0, length(inRelPos)));
        vec2 ripples = rain > 0.0 ? rainRipples(p.xz, t, rain) : vec2(0.0);
        n = normalize(n - vec3(ripples.x, 0.0, ripples.y));
    }

    vec3 v = normalize(-inRelPos);
    float cosTheta = max(dot(n, v), 0.0);
    float fresnel = 0.02 + 0.98 * pow(1.0 - cosTheta, 5.0);
    vec3 deep = (swamp ? vec3(0.018, 0.022, 0.010) : river ? vec3(0.018, 0.055, 0.060) : vec3(0.02, 0.09, 0.13)) * skyLevel(sky);
    vec3 color;
    if (!inland && (cameraFlags(scene) & CAMERA_IN_WATER) != 0u) {
        // seen from below: the sky through the waves, total internal reflection beyond ~49 degrees
        vec3 below = -normalize(n + vec3(-hx, 0.0, -hz) * 0.18 * rippleFade);
        color = waterGlow(reflect(-v, below), SEA_LEVEL, sky);
        vec3 leaving = refract(-v, below, 1.33);
        if (leaving != vec3(0.0)) {
            float through = smoothstep(0.0, 0.35, leaving.y); // grazing light stays in the water

            // the water scatters the sun's image away within some 20 m of depth, a wide faint glow is left
            float sharp = exp(-max(SEA_LEVEL - cameraWorld(scene).y, 0.0) / 6.0);
            vec3 seen = skyColorNoDiscAt(leaving, sky, 0.0);
            seen += (skyColor(leaving, sky) - seen) * sharp * sharp;
            seen += SUN_COLOR * scene.sunDir.w * mix(0.5, 12.0, sharp) * pow(max(dot(leaving, sunDir), 0.0), mix(12.0, 600.0, sharp));
            color = mix(color, seen * 0.9, through);
        }
        outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
        return;
    }
    vec3 r = reflect(-v, n);
    r.y = abs(r.y) + 1e-3; // wave normals can reflect below the horizon
    r = normalize(r);
    vec3 reflection = (cameraFlags(scene) & RENDER_NO_REFLECTIONS) != 0u ? skyColor(r, sky)
                                                                          : reflectedRadiance(inRelPos, r, sky);
    // sun glint (GGX-ish lobe) gated by the sun's visibility from the water
    vec3 keyDir = KEY_DIR;
    vec3 h = normalize(v + keyDir); // the moon's glitter path at night
    float glint = pow(max(dot(n, h), 0.0), 900.0) * 60.0;
    // shallows: water depth over the (base) terrain -> sediment turbidity, clearer water, shore foam
    float waterDepth = max(p.y - column.height, 0.0); // the bed of rivers and lakes is carved into the height
    float shallow = 1.0 - smoothstep(0.0, 7.0, waterDepth);
    vec3 sediment = (swamp ? vec3(0.035, 0.032, 0.018) : river ? vec3(0.06, 0.07, 0.05) : vec3(0.075, 0.085, 0.060)) * skyLevel(sky);
    float stir = 0.6 + 0.4 * gradientNoise(vec3(p.xz * 0.05, t * 0.05), 79u);
    deep = mix(deep, sediment, shallow * stir * (swamp ? 0.5 : 0.85));
    float keyVis = cloudShadow(p, keyDir); // clouds in front of the sun, at night of the moon
    color = mix(deep, reflection, fresnel) + KEY_COLOR * glint * fresnel * keyVis;
    color += headlampLight(inRelPos, inRelPos, n, n, v, vec3(0.02, 0.05, 0.06), 0.15, vec3(0.02));
    float alpha = mix(swamp ? 0.9 : 0.80, 1.0, fresnel);
    alpha = mix(alpha, mix(river ? 0.3 : 0.45, alpha, fresnel), (1.0 - smoothstep(0.0, river ? 1.5 : 2.5, waterDepth)) * (swamp ? 0.0 : 1.0));
    if (!inland) {
        // foam: bands running up the beach with the swash, broken by noise; a thin line right at the waterline
        float swash = sin(waterDepth * 5.0 - t * 1.3 + gradientNoise(vec3(p.xz * 0.15, t * 0.1), 80u) * 4.0);
        float breakup = gradientNoise(vec3(p.xz * 0.9, t * 0.3), 81u) * 0.5 + 0.5;
        float foam = (1.0 - smoothstep(0.0, 1.4, waterDepth)) * smoothstep(0.2, 0.9, swash) * smoothstep(0.35, 0.75, breakup);
        foam = max(foam, (1.0 - smoothstep(0.0, 0.18, waterDepth)) * smoothstep(0.25, 0.6, breakup));
        float sunVis = keyDir == sunDir ? keyVis : cloudShadow(p, sunDir);
        vec3 foamLight = SUN_COLOR * scene.sunDir.w * max(sunDir.y, 0.0) * sunVis + SKY_AMBIENT;
        color = mix(color, vec3(0.85, 0.88, 0.9) * foamLight, foam * 0.9);
        alpha = mix(alpha, 1.0, foam);
    }
    color = sceneFog(color, inRelPos, scene);
    outColor = vec4(color, alpha);
}
