//
// Created by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// The viewer's headlamp (RENDER_HEADLAMP): a spot light just beside the eye (at the eye itself neither shadows nor
// relief would show), ray-traced shadows. Direct light only: the probes average over many frames, the light of a
// moving lamp would leave trails in them. Includers declare `scene` and `tlas`; materials.glsl first (ggxSpecular),
// or define HEADLAMP_BEAM_ONLY for headlampBeam alone.

#ifndef HEADLAMP_GLSL
#define HEADLAMP_GLSL

// m
const float HEADLAMP_RANGE = 110.0;

// far away: irradiance x distance^2, in the units of KEY_COLOR
const vec3 HEADLAMP_INTENSITY = vec3(1.0, 0.93, 0.82) * 850.0;

// m^2, added to distance^2: the ground at the feet must not outshine the far walls, the exposure follows the brightest
const float HEADLAMP_SOFTNESS = 220.0;

/** Place of the lamp relative to the camera. */
vec3 headlampPosition() {
    vec3 right = normalize(vec3(scene.viewProj[0][0], scene.viewProj[1][0], scene.viewProj[2][0]));
    return right * 0.1 + vec3(0.0, 0.2, 0.0);
}

/** Light of the lamp (irradiance across the beam) at relPos, without shadows; l: direction to the lamp, d: distance (m). */
vec3 headlampBeam(vec3 relPos, out vec3 l, out float d) {
    vec3 forward = normalize(vec3(scene.viewProj[0][3], scene.viewProj[1][3], scene.viewProj[2][3]));
    vec3 toLamp = headlampPosition() - relPos;
    d = length(toLamp);
    l = toLamp / max(d, 1e-3);
    if ((cameraFlags(scene) & RENDER_HEADLAMP) == 0u || d >= HEADLAMP_RANGE) return vec3(0.0);

    // 80 .. 35 degrees off the axis: it fills the view
    float cone = smoothstep(0.17, 0.82, dot(-l, forward));
    float window = 1.0 - pow(d / HEADLAMP_RANGE, 4.0);

    return HEADLAMP_INTENSITY * cone * window * window / (d * d + HEADLAMP_SOFTNESS);
}

#ifndef HEADLAMP_BEAM_ONLY
/** Light of the lamp that comes back from the walls around, 0 .. 1 of enclosed: reaches the sides turned away from the lamp. */
vec3 headlampBounce(vec3 relPos, vec3 n, vec3 geomN, float enclosed) {
    vec3 forward = normalize(vec3(scene.viewProj[0][3], scene.viewProj[1][3], scene.viewProj[2][3]));
    float d = length(relPos);
    if (enclosed <= 0.0 || d >= HEADLAMP_RANGE) return vec3(0.0);
    float cone = smoothstep(-0.2, 0.8, dot(relPos / max(d, 1e-3), forward));
    float window = 1.0 - pow(d / HEADLAMP_RANGE, 4.0);
    return HEADLAMP_INTENSITY * vec3(1.0, 0.90, 0.78) * 0.12 * enclosed * cone * window * window * (0.6 + 0.4 * dot(n, geomN)) / (d * d + 260.0);
}

/**
 * Reflected headlamp light at relPos. rayPos: the same point where the TLAS has it (plants: before the wind),
 * enclosed: 1 in a cave x ambient occlusion (headlampBounce). No ray when the lamp is off, out of range or behind the surface.
 */
vec3 headlampLight(vec3 relPos, vec3 rayPos, vec3 n, vec3 geomN, vec3 v, vec3 albedo, float roughness, vec3 f0, float enclosed) {
    if ((cameraFlags(scene) & RENDER_HEADLAMP) == 0u) return vec3(0.0);
    vec3 l;
    float d;
    vec3 light = headlampBeam(relPos, l, d);
    vec3 bounce = albedo * headlampBounce(relPos, n, geomN, enclosed);
    if (light.r * max(dot(n, l), dot(geomN, l)) <= 0.0) return bounce;
    if ((cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u) {
        vec3 side = dot(geomN, l) >= 0.0 ? geomN : -geomN;
        vec3 origin = rayPos + side * (0.03 + d * 2e-4) + l * 0.02;
        vec3 ray = headlampPosition() - origin;
        rayQueryEXT q;
        rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF,
                              origin + scene.cameraFrac.xyz, 0.0, normalize(ray), length(ray));
        while (rayQueryProceedEXT(q)) {
        }
        if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) return bounce;
    }

    // the relief is finer than what the normal shows, no edge of it is as sharp as a lamp beside the eye would draw it
    float diffuse = mix(roughDiffuse(n, v, l), roughDiffuse(geomN, v, l), 0.35);
    return bounce + light * (albedo * diffuse + ggxSpecular(n, v, l, roughness, f0));
}
#endif

#endif
