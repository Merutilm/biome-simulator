#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-29.
//
// Mammals: bodies of src/wildlife/MammalMeshes.cpp, moved by the bones of src/wildlife/MammalRig.cpp.

#include "scene_common.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };

/** MammalBuffer::Instance */
struct MammalInstance {
    ivec4 chunk;    // chunk of 64 m, w: 1 male + 2 spotted + 256 * how far the lids are closed (0 .. 255)
    vec4 place;     // m from its corner, w: scale
    vec4 velocity;  // m/s, w: how white in winter
    vec4 tint;      // w: yaw
};

/** MammalVertex */
struct Vertex {
    vec3 position;
    uint normal;
    uint colour;
    uint bones;
    uint shares;
    uint looks;
};
layout (std430, set = 0, binding = 0) readonly buffer Instances { MammalInstance instances[]; };
layout (std430, set = 0, binding = 1) readonly buffer Vertices { Vertex vertices[]; };

// three rows for each bone
layout (std430, set = 0, binding = 9) readonly buffer Bones { vec4 bones[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;

// w: 0 smooth .. 1 fur
layout (location = 2) out vec4 outColor;

// at rest for the pattern of the fur; w: open sky
layout (location = 3) out vec4 outBody;
layout (location = 4) out vec2 outFlow; // MF_FLOW

// x: CoatPlan::pattern, y: what tells the animals apart
layout (location = 5) flat out uvec2 outKind;

// MammalBuffer, Bone
const uint BONES = 32u;
const uint MALES_ONLY = 1u << 16;
const uint FEMALES_ONLY = 1u << 17;
const uint LID = 1u << 18;

// mammals.frag
const uint SPOTS = 5u;

void main() {
    MammalInstance it = instances[gl_InstanceIndex];
    Vertex v = vertices[gl_VertexIndex];
    bool male = (it.chunk.w & 1) != 0;
    if ((v.looks & (male ? FEMALES_ONLY : MALES_ONLY)) != 0u) {
        // antlers it does not have
        outRelPos = outNormal = vec3(0.0);
        outColor = outBody = vec4(0.0);
        outFlow = vec2(0.0);
        outKind = uvec2(0u);
        gl_Position = vec4(0.0);
        return;
    }
    vec4 row0 = vec4(0.0), row1 = vec4(0.0), row2 = vec4(0.0), shares = unpackUnorm4x8(v.shares);
    for (int i = 0; i < 4; ++i) {
        uint at = (uint(gl_InstanceIndex) * BONES + ((v.bones >> (8 * i)) & 255u)) * 3u;
        row0 += shares[i] * bones[at];
        row1 += shares[i] * bones[at + 1u];
        row2 += shares[i] * bones[at + 2u];
    }

    // the bytes do not add up to exactly 1
    float whole = max(shares.x + shares.y + shares.z + shares.w, 1e-3);
    vec2 flat2 = unpackSnorm2x16(v.normal);
    vec3 n = vec3(flat2, 1.0 - abs(flat2.x) - abs(flat2.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x < 0.0 ? -1.0 : 1.0, n.y < 0.0 ? -1.0 : 1.0);
    vec4 rest = vec4(v.position, 1.0);
    if ((v.looks & LID) != 0u) {
        // a cap on the eye: it slides down over the ball
        float radius = float(v.looks >> 19) * 1e-5, closed = float((it.chunk.w >> 8) & 255) / 255.0;
        vec3 out0 = normalize(n);
        float open = acos(clamp(out0.y, -1.0, 1.0)), turned = open * mix(1.0, 2.4, closed), across = length(out0.xz);
        n = vec3(across > 1e-3 ? out0.xz / across * sin(turned) : vec2(0.0), cos(turned)).xzy;
        rest.xyz += radius * (n - out0);
    }
    vec3 p = vec3(dot(row0, rest), dot(row1, rest), dot(row2, rest)) / whole * it.place.w;
    n = normalize(vec3(dot(row0.xyz, n), dot(row1.xyz, n), dot(row2.xyz, n)));

    // +x is its left
    vec3 forward = vec3(sin(it.tint.w), 0.0, cos(it.tint.w)), left = vec3(forward.z, 0.0, -forward.x);
    outNormal = left * n.x + vec3(0.0, n.y, 0.0) + forward * n.z;
    vec3 rel = vec3(it.chunk.xyz - scene.cameraChunk.xyz) * 64.0 + it.place.xyz - scene.cameraFrac.xyz + left * p.x + vec3(0.0, p.y, 0.0) + forward * p.z;
    outRelPos = rel;

    vec4 colour = unpackUnorm4x8(v.colour);
    colour.rgb *= colour.rgb;
    if (colour.a > 0.0) {
        // the winter coat leaves the dark tips of the ears
        float dark = 1.0 - smoothstep(0.02, 0.06, dot(colour.rgb, vec3(0.3, 0.6, 0.1)));
        colour.rgb = mix(min(colour.rgb * it.tint.rgb, vec3(0.75)), vec3(0.72, 0.71, 0.70), it.velocity.w * (1.0 - dark));
    }
    outColor = colour;
    outBody = vec4(v.position, float(v.looks & 255u) / 255.0);

    // only plain fur has spots
    uint pattern = (v.looks >> 8) & 255u;
    outKind = uvec2(pattern == 0u && (it.chunk.w & 2) != 0 ? SPOTS : pattern, floatBitsToUint(it.tint.r));
    outFlow = windFlow(scene.viewProj, rel - it.velocity.xyz * FLOW_STEP, rel);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
