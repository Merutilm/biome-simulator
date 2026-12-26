//
// Created by Claude Opus 5.6 on 2026-12-26.
//
// The viewer's headlamp (RENDER_HEADLAMP): a spot light just beside the eye (at the eye itself neither shadows nor
// relief would show), ray-traced shadows. Direct light only: the probes average over many frames, the light of a
// moving lamp would leave trails in them. Includers declare `scene` and `tlas`; materials.glsl first (ggxSpecular).

#ifndef HEADLAMP_GLSL
#define HEADLAMP_GLSL

const float HEADLAMP_RANGE = 40.0; // m
const vec3 HEADLAMP_INTENSITY = vec3(1.0, 0.93, 0.82) * 40.0; // far away: irradiance x distance^2, in the units of KEY_COLOR

/**
 * Reflected headlamp light at relPos. rayPos: the same point where the TLAS has it (plants: before the wind).
 * 0 without a ray when the lamp is off, out of range or behind the surface.
 */
vec3 headlampLight(vec3 relPos, vec3 rayPos, vec3 n, vec3 geomN, vec3 v, vec3 albedo, float roughness, vec3 f0) {
    if ((cameraFlags(scene) & RENDER_HEADLAMP) == 0u) return vec3(0.0);
    vec3 right = normalize(vec3(scene.viewProj[0][0], scene.viewProj[1][0], scene.viewProj[2][0]));
    vec3 forward = normalize(vec3(scene.viewProj[0][3], scene.viewProj[1][3], scene.viewProj[2][3]));
    vec3 lamp = right * 0.1 + vec3(0.0, 0.2, 0.0);
    vec3 toLamp = lamp - relPos;
    float d = length(toLamp);
    vec3 l = toLamp / max(d, 1e-3);
    float ndl = max(dot(n, l), 0.0);
    float cone = smoothstep(0.64, 0.91, dot(-l, forward)); // 50 .. 25 degrees off the axis
    if (d >= HEADLAMP_RANGE || ndl * cone <= 0.0) return vec3(0.0);
    if ((cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u) {
        vec3 side = dot(geomN, l) >= 0.0 ? geomN : -geomN;
        vec3 origin = rayPos + side * (0.03 + d * 2e-4) + l * 0.02;
        vec3 ray = lamp - origin;
        rayQueryEXT q;
        rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                              origin + scene.cameraFrac.xyz, 0.0, normalize(ray), length(ray));
        while (rayQueryProceedEXT(q)) {
        }
        if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) return vec3(0.0);
    }
    float window = 1.0 - pow(d / HEADLAMP_RANGE, 4.0);
    vec3 light = HEADLAMP_INTENSITY * cone * window * window / (d * d + 9.0); // wide reflector: no glare close by
    return light * (albedo * ndl + ggxSpecular(n, v, l, roughness, f0));
}

#endif
