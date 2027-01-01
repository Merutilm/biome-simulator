#version 460
#extension GL_GOOGLE_include_directive : require
//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Vertex pulling from the shared vertex pool (gl_VertexIndex = uint16 index + the chunk's vertexOffset). gl_InstanceIndex = chunk table slot (firstInstance of the indirect command).
// Chunk origin minus camera is evaluated in integers first, so precision does not depend on the distance
// from the world origin.

#include "terrain_common.glsl"
#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Pool { PackedVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Chunks { ChunkEntry chunks[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outWorldPos;
layout (location = 2) out vec3 outNormal;

invariant gl_Position; // the depth pass and the shading pass must agree exactly

void main() {
    PackedVertex v = vertices[gl_VertexIndex];
    ivec4 chunk = chunks[gl_InstanceIndex].coordLevel;

    // like chunkOrigin in TerrainLayout.hpp; negative: CAVE_LEVEL
    vec3 origin = chunk.w < 0 ? vec3(chunk.xyz - scene.cameraChunk.xyz * (1 << -chunk.w)) * (CHUNK_SIZE0 / float(1 << -chunk.w))
                              : vec3(chunk.xyz * (1 << chunk.w) - scene.cameraChunk.xyz) * CHUNK_SIZE0;
    vec3 rel = origin - scene.cameraFrac.xyz + v.local;

    // below the finer ground, whose grass it would hide in every hollow; it still closes the seams to the chunks that wait
    rel.y -= float(chunks[gl_InstanceIndex].mesh.w) * exp2(float(chunk.w)) * CHUNK_SIZE0 / float(CHUNK_CELLS);
    outRelPos = rel;
    outWorldPos = rel + cameraWorld(scene);
    outNormal = decodeNormal(v.normalOct);
    gl_Position = scene.viewProj * vec4(rel, 1.0);
}
