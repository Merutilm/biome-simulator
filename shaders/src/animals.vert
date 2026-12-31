#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Birds, fish and insects: bodies of src/wildlife/AnimalMeshes.cpp, moved by their joints.

#include "scene_common.glsl"
#include "wind.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#define ANIMAL_BINDING 0
#include "animals.glsl"

/** AnimalVertex, without the padding of vec3. */
struct Vertex {
    vec4 position; // w: bits of the part
    vec4 normal;   // w: shade
};
layout (std430, set = 0, binding = 1) readonly buffer Vertices { Vertex vertices[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;
layout (location = 2) out vec3 outColor;

// xyz: place on the body for the pattern of the feathers, w: kind; insects: y: 0 body, 1 .. 2 from the root of a wing to its
// edge, w: kind + pattern / 8
layout (location = 3) out vec4 outBody;
layout (location = 4) out vec2 outFlow; // MF_FLOW

// AnimalKind, AnimalMeshes::Part
const uint BIRD = 0u;
const uint FISH = 1u;
const uint BEE = 3u;
const uint DRAGONFLY = 4u;
const uint MOTH = 5u;
const uint WING = 1u;
const uint HIND_WING = 3u;
const float TWO_PI = 6.2831853;

/** Turns about an axis along x through a pivot, a > 0: what lies in front goes down. */
void bend(inout vec3 p, inout vec3 n, vec3 pivot, float a) {
    float c = cos(a), s = sin(a);
    p -= pivot;
    p.yz = vec2(c * p.y - s * p.z, s * p.y + c * p.z);
    n.yz = vec2(c * n.y - s * n.z, s * n.y + c * n.z);
    p += pivot;
}

void moveBird(inout vec3 p, inout vec3 n, uint part, AnimalInstance it) {
    float a = TWO_PI * it.velocity.w, flap = it.pose.w;
    if (part == WING) {
        // held a little up while gliding; the hand follows the arm
        float side = sign(p.x), x = abs(p.x);
        float arm = 0.10 + flap * 0.75 * sin(a), hand = arm - 0.12 + flap * 0.65 * sin(a - 1.1);
        const float WRIST = 0.22;
        float inner = min(x, WRIST), outer = max(x - WRIST, 0.0);
        float turned = x < WRIST ? arm : hand;
        p.y += sin(arm) * inner + sin(hand) * outer;
        p.x = side * (cos(arm) * inner + cos(hand) * outer);
        p.z -= 0.25 * flap * max(sin(a - 0.6), 0.0) * outer;
        n = normalize(vec3(-side * sin(turned) * n.y, cos(turned) * n.y, n.z));
    } else {
        p.y -= 0.025 * flap * sin(a);
    }
}

void moveFish(inout vec3 p, inout vec3 n, AnimalInstance it) {
    // a wave runs from the head to the tail and grows
    float grows = 0.02 + 0.16 * pow(clamp(0.5 - p.z, 0.0, 1.0), 2.0), k = 5.0;
    float a = TWO_PI * it.velocity.w + k * p.z;
    p.x += it.pose.w * grows * sin(a);
    n.z -= n.x * it.pose.w * grows * k * cos(a);
}

/** folded: 0 .. 1 how far the wings of one that sits are held up. */
void moveInsect(inout vec3 p, inout vec3 n, uint kind, uint part, float folded, AnimalInstance it) {
    float a = TWO_PI * it.velocity.w, flies = it.pose.w, up;
    if (kind == DRAGONFLY) {
        // the hind wings beat against the ones in front
        up = 0.06 + 0.42 * sin(part == HIND_WING ? a + 2.2 : a);
    } else if (kind == BEE) {
        up = 0.0;
    } else {
        // down fast, up again slowly; the hind wings follow
        float at = part == HIND_WING ? a - 0.35 : a;
        float beat = 0.42 + 0.92 * cos(at + 0.35 * sin(at));
        up = mix(mix(0.12, 1.42, folded), beat, flies);
        p.y -= (part == WING || part == HIND_WING ? 1.0 : 0.6) * 0.05 * flies * cos(a);
    }
    if (part != WING && part != HIND_WING || kind == BEE) return;
    float side = sign(p.x), x = abs(p.x), c = cos(up), s = sin(up);
    p.x = side * c * x;
    p.y += s * x;
    n = vec3(-side * s, c, 0.0);
}

void main() {
    AnimalInstance it = animals[gl_InstanceIndex];
    Vertex v = vertices[gl_VertexIndex];
    uint kind = uint(it.chunk.w) & 15u, part = floatBitsToUint(v.position.w);
    vec3 p = v.position.xyz, n = v.normal.xyz;
    outBody = vec4(p + vec3(it.colour.r * 91.0, 0.0, it.place.w * 57.0), float(kind));
    if (kind == BIRD) {
        moveBird(p, n, part, it);
    } else if (kind == FISH) {
        moveFish(p, n, it);
    } else {
        float pattern = floor(it.colour.w * 0.5);
        outBody = vec4(p.x, part == WING || part == HIND_WING ? 1.0 + clamp(v.normal.w, 0.0, 1.0) : 0.0, p.z, float(kind) + pattern / 8.0 + 0.01);
        moveInsect(p, n, kind, part, it.colour.w - 2.0 * pattern, it);
    }
    p *= it.place.w;

    // roll, pitch, yaw
    float cr = cos(it.pose.z), sr = sin(it.pose.z);
    p.xy = vec2(cr * p.x - sr * p.y, sr * p.x + cr * p.y);
    n.xy = vec2(cr * n.x - sr * n.y, sr * n.x + cr * n.y);
    bend(p, n, vec3(0.0), -it.pose.y);
    vec3 forward = vec3(sin(it.pose.x), 0.0, cos(it.pose.x)), right = vec3(forward.z, 0.0, -forward.x);
    p = right * p.x + vec3(0.0, p.y, 0.0) + forward * p.z;
    outNormal = right * n.x + vec3(0.0, n.y, 0.0) + forward * n.z;
    vec3 rel = vec3(it.chunk.xyz - scene.cameraChunk.xyz) * 64.0 + it.place.xyz - scene.cameraFrac.xyz + p;
    outRelPos = rel;

    // white belly, dark beaks
    float shade = v.normal.w;
    const vec3 PALE = vec3(0.62, 0.62, 0.60);
    outColor = shade > 0.0 ? mix(it.colour.rgb, PALE, shade) : mix(it.colour.rgb, vec3(0.012, 0.010, 0.009), -shade);
    outFlow = windFlow(scene.viewProj, rel - it.velocity.xyz * FLOW_STEP, rel);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
