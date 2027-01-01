//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Shared layouts between C++ (src/terrain/TerrainLayout.hpp) and shaders.

#ifndef TERRAIN_COMMON_GLSL
#define TERRAIN_COMMON_GLSL

const int CHUNK_CELLS = 32;
const int CHUNK_SAMPLES = CHUNK_CELLS + 3; // -1 .. 33
const int FACE_SAMPLES = CHUNK_CELLS * 2 + 1; // transition face lattice per edge (half voxels)
const int HOLE_CHUNKS = 4;
const uint NO_TRANSITION = 7u;
const uint EXTRACT_WRITE = 1u;
const uint EXTRACT_TRANSITION = 2u;
const uint EXTRACT_EDGES = 4u;
const int LATTICE_POINTS = CHUNK_CELLS + 1;
const uint MAX_CHUNK_VERTICES = 65535u;
const uint ROCK_INSTANCE_BIT = 0x400000u; // with VEGETATION_INSTANCE_BIT: boulders, dripstones

// with VEGETATION_INSTANCE_BIT: crystals (ROCK_INSTANCE_BIT, too) and mushrooms
const uint GLOW_INSTANCE_BIT = 0x200000u;

// rays that must not hit plants (Constants::TERRAIN_RAY_MASK)
const uint TERRAIN_RAY_MASK = 0x01u;

// rays that look only for boulders (Constants::ROCK_RAY_MASK)
const uint ROCK_RAY_MASK = 0x04u;

// of the terrain only the chunks that stay (Constants::PLANNED_RAY_MASK)
const uint PLANNED_RAY_MASK = 0x08u;
const uint VEGETATION_INSTANCE_BIT = 0x800000u; // TLAS instanceCustomIndex of trees (Constants::VEGETATION_INSTANCE_BIT)
// transition cell depth in voxels: the half-resolution face sits this far inside the chunk
const float TRANSITION_WIDTH = 0.5;
const float CHUNK_SIZE0 = 64.0;            // LOD 0 chunk edge (m)

struct ChunkPassParams {
    vec4 origin;   // xyz: world position of cell (0,0,0), w: voxel size
    uvec4 a;       // x: seed, y: scratch base (floats), z: batch slot, w: mode
    uvec4 b;       // x: base triangle in the pool, y: triangle capacity, z: transition face | taper faces << 8
    vec4 hole;     // xyz: world min of the next finer level's region, w: its voxel size (0 = not touching)
    uvec4 c;       // x: base vertex in the vertex pool, y: vertex capacity
};

struct ChunkEntry {
    ivec4 coordLevel; // chunk coordinate in its level, level
    uvec4 mesh;       // base vertex, first triangle, triangle count, 1: sunk by a voxel, as the chunks that replace it are there
};

struct PackedVertex {
    vec3 local;       // chunk-local position (m)
    uint normalOct;   // packSnorm2x16(octahedral normal)
};

// sample s in [0, CHUNK_SAMPLES)^3 is cell coordinate s - 1
uint chunkSampleIndex(ivec3 s) {
    return uint(s.x + CHUNK_SAMPLES * (s.y + CHUNK_SAMPLES * s.z));
}

const uint CHUNK_SAMPLE_COUNT = uint(CHUNK_SAMPLES * CHUNK_SAMPLES * CHUNK_SAMPLES);

// transition face f: axis f >> 1, side f & 1 (0: cell coordinate 0, 1: CHUNK_CELLS).
// Face lattice (i, j) runs along axes faceU(f), faceV(f) in half voxels.
int faceAxis(uint face) { return int(face >> 1); }
int faceU(uint face) { return (faceAxis(face) + 1) % 3; }
int faceV(uint face) { return (faceAxis(face) + 2) % 3; }

// position in half-voxel units of face lattice point (i, j)
ivec3 faceLatticeHalf(uint face, ivec2 ij) {
    ivec3 h = ivec3(0);
    h[faceAxis(face)] = (face & 1u) == 1u ? CHUNK_CELLS * 2 : 0;
    h[faceU(face)] = ij.x;
    h[faceV(face)] = ij.y;
    return h;
}

uint faceSampleIndex(ivec2 ij) {
    return uint(ij.x + FACE_SAMPLES * ij.y);
}

/*
 * Lengyel's regular cell shrink next to a transition face: a vertex within one voxel of the face moves inward by
 * TRANSITION_WIDTH * (1 - distance) voxels, so the face itself becomes the transition cells' half-resolution face.
 * Taper faces (side faces whose neighbour has no transition on the same plane) scale the move to zero at that face,
 * keeping the chunk's side faces identical to the untransformed neighbour's (closes the hole-box edge lines).
 */
vec3 transitionShift(precise vec3 local, float voxel, uint transition) {
    uint face = transition & 7u;
    if (face == NO_TRANSITION) {
        return local;
    }
    float extent = float(CHUNK_CELLS) * voxel;
    int axis = faceAxis(face);
    float dist = (face & 1u) == 1u ? extent - local[axis] : local[axis];
    float u = dist / voxel;
    if (u >= 1.0) {
        return local;
    }
    precise float amount = TRANSITION_WIDTH * (1.0 - u) * voxel;
    uint taper = (transition >> 8) & 63u;
    for (uint side = 0u; side < 6u; ++side) {
        if ((taper & (1u << side)) != 0u) {
            int b = int(side >> 1);
            float sideDist = (side & 1u) == 1u ? extent - local[b] : local[b];
            amount *= clamp(sideDist / voxel, 0.0, 1.0);
        }
    }
    local[axis] += (face & 1u) == 1u ? -amount : amount;
    return local;
}

vec2 signNotZero(vec2 v) {
    return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0);
}

uint encodeNormal(vec3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    vec2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * signNotZero(n.xy);
    return packSnorm2x16(e);
}

vec3 decodeNormal(uint packed) {
    vec2 e = unpackSnorm2x16(packed);
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) {
        n.xy = (1.0 - abs(n.yx)) * signNotZero(n.xy);
    }
    return normalize(n);
}

/**
 * Smooth normal n of a terrain triangle, led back to the triangle's own normal where the two disagree. The density
 * gradient at a sharp edge or in a gap about one voxel wide can point across the surface or even into the rock, and
 * such a triangle would stay black in any light. across = outward normal of the triangle, of any length.
 */
vec3 supportedNormal(vec3 n, vec3 across) {
    float size = length(across);
    if (size <= 0.0) return n;
    vec3 facet = across / size;
    return normalize(mix(facet, n, smoothstep(-0.1, 0.6, dot(n, facet))));
}

#endif
