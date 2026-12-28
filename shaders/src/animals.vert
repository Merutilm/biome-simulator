#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Deer, birds and fish: bodies of src/wildlife/AnimalMeshes.cpp, moved by their joints.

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

// xyz: place on the body for the pattern of the fur, w: kind
layout (location = 3) out vec4 outBody;
layout (location = 4) out vec2 outFlow; // MF_FLOW

// AnimalKind, AnimalMeshes::Part
const uint DEER = 0u;
const uint BIRD = 1u;
const uint BODY = 0u;
const uint NECK = 1u;
const uint HEAD = 2u;
const uint ANTLER = 3u;
const uint LEG = 4u;
const uint WING = 5u;
const uint TAIL = 6u;
const float TWO_PI = 6.2831853;

/** Turns about an axis along x through a pivot, a > 0: what lies in front goes down. */
void bend(inout vec3 p, inout vec3 n, vec3 pivot, float a) {
    float c = cos(a), s = sin(a);
    p -= pivot;
    p.yz = vec2(c * p.y - s * p.z, s * p.y + c * p.z);
    n.yz = vec2(c * n.y - s * n.z, s * n.y + c * n.z);
    p += pivot;
}

void moveDeer(inout vec3 p, inout vec3 n, uint part, AnimalInstance it) {
    float phase = it.velocity.w, run = it.pose.w, speed = length(it.velocity.xyz);
    float moving = smoothstep(0.05, 0.6, speed), gallop = smoothstep(3.0, 6.0, speed);
    if (part == LEG) {
        bool hind = p.z < 0.0, left = p.x > 0.0;

        // walking: one after the other; at a gallop first the fore legs, then the hind ones
        float walking = (hind ? 0.0 : 0.25) + (left ? 0.0 : 0.5), galloping = (hind ? 0.5 : 0.0) + (left ? 0.0 : 0.08);
        float a = TWO_PI * (phase + mix(walking, galloping, gallop));
        vec3 hip = vec3(p.x, 0.80, hind ? -0.40 : 0.30), knee = vec3(p.x, 0.43, hind ? -0.49 : 0.31);
        float reach = moving * mix(0.36, 0.85, gallop);
        float lift = moving * max(cos(a), 0.0) * mix(0.7, 1.5, gallop);

        // the shank folds back while the leg swings forward
        float below = smoothstep(0.47, 0.39, p.y);
        if (below > 0.0) bend(p, n, knee, below * (hind ? 0.8 : 1.0) * lift);
        bend(p, n, hip, -reach * sin(a) * smoothstep(0.88, 0.62, p.y) - 0.25 * lift * below);
    }
    if (part == NECK || part == HEAD || part == ANTLER) {
        float down = it.colour.w, nod = 0.05 * moving * sin(TWO_PI * 2.0 * phase) + 0.03 * sin(scene.cameraFrac.w * 1.3 + it.place.x);
        if (down > 0.5) nod += 0.06 * sin(scene.cameraFrac.w * 5.0 + it.place.z * 3.0) * (down - 0.5);
        vec3 nape = vec3(0.0, 1.33, 0.62), shoulder = vec3(0.0, 0.90, 0.36);
        float along = part == NECK ? smoothstep(0.86, 1.22, p.y) : 1.0;

        // it stretches down to the grass
        if (part != NECK) bend(p, n, nape, -0.75 * down + 0.35 * gallop);
        p += (nape - shoulder) * 0.22 * down * along;
        bend(p, n, shoulder, along * (1.95 * down + 0.45 * gallop + nod));
    }

    // the back arches and stretches at a gallop
    p.y += gallop * (0.09 * sin(TWO_PI * phase) + 0.05 * p.z * cos(TWO_PI * phase)) + 0.012 * moving * sin(2.0 * TWO_PI * phase);

    // legs that reach far apart carry it lower
    p.y -= 0.04 * moving;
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

void main() {
    AnimalInstance it = animals[gl_InstanceIndex];
    Vertex v = vertices[gl_VertexIndex];
    uint kind = uint(it.chunk.w) & 15u, part = floatBitsToUint(v.position.w);
    vec3 p = v.position.xyz, n = v.normal.xyz;
    outBody = vec4(p + vec3(it.colour.r * 91.0, 0.0, it.place.w * 57.0), float(kind));
    if (kind == DEER) {
        moveDeer(p, n, part, it);
        if (part == ANTLER && it.chunk.w < 16) p = vec3(0.0, 0.9, 0.3); // hidden in the chest
    } else if (kind == BIRD) {
        moveBird(p, n, part, it);
    } else {
        moveFish(p, n, it);
    }
    p *= it.place.w;

    // roll, pitch, yaw; the legs of a deer stay upright on a slope
    float cr = cos(it.pose.z), sr = sin(it.pose.z);
    p.xy = vec2(cr * p.x - sr * p.y, sr * p.x + cr * p.y);
    n.xy = vec2(cr * n.x - sr * n.y, sr * n.x + cr * n.y);
    if (kind == DEER) {
        p.y += p.z * tan(it.pose.y);
    } else {
        bend(p, n, vec3(0.0), -it.pose.y);
    }
    vec3 forward = vec3(sin(it.pose.x), 0.0, cos(it.pose.x)), right = vec3(forward.z, 0.0, -forward.x);
    p = right * p.x + vec3(0.0, p.y, 0.0) + forward * p.z;
    outNormal = right * n.x + vec3(0.0, n.y, 0.0) + forward * n.z;
    vec3 rel = vec3(it.chunk.xyz - scene.cameraChunk.xyz) * 64.0 + it.place.xyz - scene.cameraFrac.xyz + p;
    outRelPos = rel;

    // white belly and tail, dark hooves and beaks
    float shade = v.normal.w;
    vec3 pale = kind == DEER ? mix(it.colour.rgb, vec3(0.50, 0.44, 0.36), 0.85) : vec3(0.62, 0.62, 0.60);
    outColor = shade > 0.0 ? mix(it.colour.rgb, pale, shade) : mix(it.colour.rgb, vec3(0.012, 0.010, 0.009), -shade);
    if (part == ANTLER) outColor = mix(vec3(0.16, 0.11, 0.07), vec3(0.45, 0.38, 0.28), shade);
    outFlow = windFlow(scene.viewProj, rel - it.velocity.xyz * FLOW_STEP, rel);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
