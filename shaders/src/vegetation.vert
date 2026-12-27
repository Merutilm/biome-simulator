#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Vegetation: vertex pulling from the vegetation pool (gl_VertexIndex = index + mesh base), per-instance yaw / scale /
// position relative to the camera's LOD-0 chunk (the same transform as the TLAS instance).

#include "scene_common.glsl"
#include "vegetation_common.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Vertices { VegetationVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Instances { VegetationInstance instances[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;
layout (location = 2) out vec3 outAlbedo;
layout (location = 3) flat out uint outMaterial;
layout (location = 4) out float outHeight; // canopy occlusion term (m above the root)
layout (location = 5) out vec2 outUv;      // leaf cards: card uv (u across, v base -> tip)
layout (location = 6) flat out uint outKind; // bits 0-1 leaf card variant (3 none), 2 rock instance, 3 grass, 4 in a cave, 6 ice, 7 crystal, 8 dry
layout (location = 7) out vec3 outRestPos; // before the wind: where the TLAS has this point

invariant gl_Position; // the depth pass and the shading pass must agree exactly

void main() {
    VegetationVertex v = vertices[gl_VertexIndex];
    VegetationInstance inst = instances[gl_InstanceIndex];
    mat3 rotation = yawRotation(inst.positionYaw.w);
    vec3 rel = inst.positionYaw.xyz - scene.cameraFrac.xyz + rotation * (v.position * inst.params.x * vec3(1.0, inst.params.w, 1.0));
    outRestPos = rel;
    if (inst.params.z < 0.5) {
        // sway in the macro wind: the plant bends with the square of the height (trunk stiff at the root), the thick
        // trunks of the tallest trees less; leaves flutter on top; logs and rocks lie still (low)
        float hgt = max(v.position.y * inst.params.x, 0.0);
        vec2 worldXZ = rel.xz + scene.cameraFrac.xz + vec2(scene.cameraChunk.xz) * 64.0;
        float time = scene.cameraFrac.w;
        float gust = windGust(worldXZ, time) * (1.0 + 1.6 * stormLevel(scene));
        float k = hgt * hgt * 0.0011 / (1.0 + hgt * hgt / 1225.0) * gust * (1.0 + 0.25 * sin(time * 1.7 + dot(worldXZ, vec2(0.11, 0.07))));
        rel.xz += WIND_DIRECTION * k;
        rel.y -= k * k * 0.5 / max(hgt, 0.5);
        if ((v.packed >> 30) == 1u) {
            rel += vec3(sin(time * 6.1 + dot(v.position, vec3(5.3, 3.1, 4.7))), 0.0,
                        cos(time * 5.3 + dot(v.position, vec3(3.7, 4.9, 2.3)))) * 0.025 * gust * min(hgt * 0.3, 1.0);
        }
    }
    outRelPos = rel;
    outNormal = rotation * normalize(unpackVegetationNormal(v.packed) / vec3(1.0, inst.params.w, 1.0));
    vec3 albedo = unpackVegetationAlbedo(v.packed);
    outMaterial = v.packed >> 30;
    outKind = 3u;
    outUv = vec2(0.0);
    if (outMaterial == 1u) {
        // leaves: the 4 blue bits hold the card corner (0-1) and variant (2-3); blue follows green
        uint bits = (v.packed >> 26) & 15u;
        outKind = bits >> 2;
        uint corner = bits & 3u;
        outUv = vec2(corner == 1u || corner == 2u ? 1.0 : 0.0, corner >= 2u ? 1.0 : 0.0);
        albedo.b = leafBlue(albedo);
    }
    uint kind = uint(inst.params.z + 0.5);
    if (kind != KIND_PLANT && kind != KIND_MUSHROOM) outKind |= 4u;
    if (kind >= KIND_WET_ROCK) outKind |= 16u;
    if (kind == KIND_ICE) outKind |= 64u;
    if (kind == KIND_CRYSTAL) outKind |= 128u;
    if (kind == KIND_DRY_ROCK) outKind |= 256u;
    outAlbedo = albedo * sqrt(inst.params.y); // per-instance tint (albedo is sqrt-stored)
    outHeight = v.position.y;
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
