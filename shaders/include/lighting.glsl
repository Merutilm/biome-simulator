//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Indirect light for surface shaders:
//   - probe GI: two camera-centred, world-anchored grids of irradiance probes (SH L1, RGB), updated by gi_update.comp
//     with ray queries (sky on a miss, the lit hit surface plus the previous probes' light on a hit: multi-bounce).
//     Lookup: trilinear over the 8 surrounding probes of the finest cascade that contains the point, weighted by
//     validity (probes inside rock are dropped) and by facing (probes behind the surface count less).
//     Outside both cascades: analytic sky ambient.
//   - RT AO: short cosine-weighted rays (fine contact occlusion the 4 m probe grid cannot resolve), noisy per frame,
//     resolved by TAA.
// Includers declare `scene`, `tlas` and, when GI is bound, define GI_BINDING (set 0) before including.

#ifndef LIGHTING_GLSL
#define LIGHTING_GLSL

const int GI_DX = 32;
const int GI_DY = 16;
const int GI_DZ = 32;
const int GI_PROBES_PER_CASCADE = GI_DX * GI_DY * GI_DZ;
const int GI_CASCADES = 2;
const int GI_SPACING[2] = int[2](4, 32); // m; divide 64 so the grid stays aligned with the chunk grid
const uint RENDER_NO_GI = 32u;
const uint RENDER_NO_AO = 64u;
const uint RENDER_DEBUG_GI = 128u; // surfaces show grey x indirect light only

struct GiProbe {
    vec4 r; // SH L1 coefficients (L00, L1-1, L10, L11) of the incoming radiance, per colour channel
    vec4 g;
    vec4 b;
    ivec4 key; // xyz: world probe index the data belongs to, w: 0 empty, else GI_SAMPLES | GI_VALID | back face share << 16
};
const uint GI_SAMPLES = 0xFFu; // key.w: updates averaged so far
const uint GI_VALID = 0x100u;  // key.w: outside rock

#ifdef GI_BINDING
#ifndef GI_BUFFER_QUALIFIER
#define GI_BUFFER_QUALIFIER readonly
#endif
layout (std430, set = 0, binding = GI_BINDING) GI_BUFFER_QUALIFIER buffer GiProbes {
    ivec4 giOrigin[2]; // per cascade: world probe index of the grid's min corner, w spacing
    vec4 giParams;     // x: enabled (probes filled)
    GiProbe giProbes[];
};

// GI_DX / GI_DY / GI_DZ must be powers of two (giSlot masks the world index)
int giSlot(int cascade, ivec3 world) {
    ivec3 dims = ivec3(GI_DX, GI_DY, GI_DZ);
    // GLSL leaves % undefined for negative operands: the grid sizes are powers of two, so mask (two's complement)
    ivec3 m = world & (dims - 1);
    return cascade * GI_PROBES_PER_CASCADE + (m.y * GI_DZ + m.z) * GI_DX + m.x;
}

vec3 giProbeIrradiance(GiProbe p, vec3 n) {
    // E(n) / pi from SH L1 (Ramamoorthi & Hanrahan 2001): A0 = pi, A1 = 2 pi / 3
    vec4 basis = vec4(0.886227, 1.023328 * n.y, 1.023328 * n.z, 1.023328 * n.x) / 3.14159265;
    return max(vec3(dot(p.r, basis), dot(p.g, basis), dot(p.b, basis)), vec3(0.0));
}

/**
 * Probe irradiance / pi at a surface point (camera-relative); coverage: how far the cascades cover it.
 * underground (0 .. 1) drops the coarse cascade: its probes are 32 m apart, the ones in daylight would reach the caves.
 */
vec3 giLookup(vec3 relPos, vec3 n, float underground, out float coverage) {
    coverage = 0.0;
    vec3 result = vec3(0.0);
    for (int c = 0; c < GI_CASCADES; ++c) {
        int s = GI_SPACING[c];
        // probe space: world index of the point, computed from the camera chunk so float stays small
        vec3 local = (scene.cameraFrac.xyz + relPos + n * float(s) * 0.25) / float(s);
        ivec3 chunkBase = scene.cameraChunk.xyz * (64 / s);
        ivec3 cell = ivec3(floor(local));
        vec3 f = local - vec3(cell);
        ivec3 world = chunkBase + cell;
        ivec3 rel = world - giOrigin[c].xyz;
        if (any(lessThan(rel, ivec3(0))) || any(greaterThanEqual(rel, ivec3(GI_DX - 1, GI_DY - 1, GI_DZ - 1)))) continue;
        // fade near the cascade border (2 cells)
        vec3 edge = min(vec3(rel) + f, vec3(GI_DX - 1, GI_DY - 1, GI_DZ - 1) - vec3(rel) - f);
        float border = clamp(min(edge.x, min(edge.y, edge.z)) / 2.0, 0.0, 1.0);
        vec3 sum = vec3(0.0);
        float wsum = 0.0;
        for (int i = 0; i < 8; ++i) {
            ivec3 o = ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
            GiProbe p = giProbes[giSlot(c, world + o)];
            if ((uint(p.key.w) & GI_VALID) == 0u || p.key.xyz != world + o) continue;
            vec3 t = mix(1.0 - f, f, vec3(o));
            float w = t.x * t.y * t.z;
            // facing: probes behind the surface see the other side
            vec3 toProbe = normalize((vec3(o) - f) * float(s) + n * 0.01);
            w *= 0.05 + 0.95 * smoothstep(-0.3, 0.4, dot(toProbe, n));
            sum += giProbeIrradiance(p, n) * w;
            wsum += w;
        }
        if (wsum < 1e-4) continue;
        vec3 value = sum / wsum;
        float take = border * (1.0 - coverage) * (c == 0 ? 1.0 : 1.0 - underground);
        result += value * take;
        coverage += take;
        if (coverage > 0.999) break;
    }
    return result;
}
#endif

/**
 * Ambient irradiance (/ pi, scene units) at a surface point: probe GI where available, else the analytic sky (none underground).
 * through: share of the light of the other side that gets through, for leaves. Without it the probes give a leaf that looks away from the
 * only light nothing at all
 */
vec3 ambientIrradiance(vec3 relPos, vec3 n, vec3 geomN, float underground, float through) {
    // sky from above, a little ground bounce from below (used where no probe covers the point)
    vec3 skyAmbient = SKY_AMBIENT * (0.55 + 0.45 * n.y) + SKY_AMBIENT * 0.12 * (0.5 - 0.5 * n.y);
    skyAmbient *= 1.0 - underground;
#ifdef GI_BINDING
    if (giParams.x > 0.5 && (cameraFlags(scene) & RENDER_NO_GI) == 0u) {
        float coverage;
        // light of both sides: only the part that changes from one side to the other gets smaller
        vec3 gi = giLookup(relPos, geomN * (1.0 - 2.0 * through), underground, coverage);
        // shading-normal response: scale the probe value by the sky term's normal dependence
        // the probes see the geometric normal; the shading normal (textures) modulates it
        float response = (0.5 + 0.5 * dot(n, vec3(0.0, 1.0, 0.0)) + 0.35 * dot(n - geomN, vec3(0.0, 1.0, 0.0)));
        response = mix(clamp(response / max(0.5 + 0.5 * geomN.y, 0.15), 0.5, 1.6), 1.0, 2.0 * through);

        // the probes answer too slowly to a flash of lightning
        vec3 flash = FLASH_SKY * 0.09 * SKY_LIGHT.flash * (0.55 + 0.45 * n.y) * (1.0 - underground);
        return mix(skyAmbient, gi * mix(response, 1.0, underground) + flash, coverage); // caves: light comes from anywhere
    }
#endif
    return skyAmbient;
}

vec3 ambientIrradiance(vec3 relPos, vec3 n, vec3 geomN, float underground) { return ambientIrradiance(relPos, n, geomN, underground, 0.0); }

/** Light arriving along r on a glossy surface: the open sky, underground the probes' light from that side. */
vec3 reflectedAmbient(vec3 relPos, vec3 r, float underground) {
    vec3 result = underground < 1.0 ? SKY_AMBIENT_RADIANCE(r) * smoothstep(-0.2, 0.2, r.y) * (1.0 - underground) : vec3(0.0);
#ifdef GI_BINDING
    if (underground > 0.0 && giParams.x > 0.5 && (cameraFlags(scene) & RENDER_NO_GI) == 0u) {
        float coverage;
        result += giLookup(relPos, r, 1.0, coverage) * underground;
    }
#endif
    return result;
}

#ifndef LIGHTING_NO_AO
float interleavedGradientNoise(vec2 pixel, float frame) {
    pixel += 5.588238 * mod(frame, 64.0);
    return fract(52.9829189 * fract(0.06711056 * pixel.x + 0.00583715 * pixel.y));
}

/** Contact AO from 1 short cosine-weighted ray per pixel and frame (TAA accumulates; fragment shaders only). */
float rtAmbientOcclusion(vec3 relPos, vec3 n, float distance) {
    if (distance > 60.0 || (cameraFlags(scene) & (RENDER_NO_AO | RENDER_NO_SHADOWS)) != 0u) return 1.0;
    const float RANGE = 3.0;
    float frame = floor(scene.cameraFrac.w * 60.0);
    float occlusion = 0.0;
    vec3 t = normalize(abs(n.y) < 0.9 ? cross(n, vec3(0, 1, 0)) : cross(n, vec3(1, 0, 0)));
    vec3 b = cross(n, t);
    vec3 origin = relPos + scene.cameraFrac.xyz + n * (0.04 + distance * 2e-4);
    for (int i = 0; i < 1; ++i) {
        float u1 = interleavedGradientNoise(gl_FragCoord.xy, frame * 2.0 + float(i));
        float u2 = fract(interleavedGradientNoise(gl_FragCoord.yx + 17.0, frame * 2.0 + float(i)) + 0.618 * float(i));
        float r = sqrt(u1);
        float phi = 6.2831853 * u2;
        vec3 dir = normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(max(1.0 - u1, 0.0)));
        rayQueryEXT q;
        rayQueryInitializeEXT(q, tlas, gl_RayFlagsTerminateOnFirstHitEXT | gl_RayFlagsOpaqueEXT, 0xFF, origin, 0.0, dir, RANGE);
        while (rayQueryProceedEXT(q)) {
        }
        if (rayQueryGetIntersectionTypeEXT(q, true) != gl_RayQueryCommittedIntersectionNoneEXT) {
            float h = rayQueryGetIntersectionTEXT(q, true) / RANGE;
            occlusion += 1.0 - h * h;
        }
    }
    float ao = 1.0 - occlusion * 0.85;
    return mix(ao, 1.0, smoothstep(40.0, 60.0, distance));
}
#endif

#endif
