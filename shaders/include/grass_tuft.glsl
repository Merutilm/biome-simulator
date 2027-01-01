//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// One tuft of grass or a piece on the ground, 16 bytes: written by grass_generate.comp, read by grass_cull.comp and grass.vert.

#ifndef GRASS_TUFT_GLSL
#define GRASS_TUFT_GLSL

struct Tuft {
    // x and z in the chunk, 16 bits each over -1 .. 65 m
    uint place;

    // m in the chunk
    float y;

    // yaw 8 | height 8 (x 2 m / 255) | variant 4 | tint 4 | rank 8
    uint packed;

    // rise of the ground along x and z, 8 bits each over -1.3 .. 1.3 | temperature 8 (-20 .. 31 degC) | moisture 8
    uint ground;
};

// variant of what is no grass: the tint bits hold its kind (0 .. 14 pieces on the ground, 15 water weed), the lowest two
// bits of the moisture its mesh
const uint GRASS_SPECIAL = 15u;

const uint KIND_WEED = 15u;

const float GRASS_FULL_DENSITY = 18.0;

// m up to which the pieces on the ground are seen
const float PIECES_RADIUS = 16.0;

Tuft packTuft(vec3 local, uint yaw8, uint height8, uint variant, uint tint4, uint rank8, vec2 rise, uint temperature8, uint moisture8) {
    uvec2 at = uvec2(clamp((local.xz + 1.0) / 66.0, 0.0, 1.0) * 65535.0 + 0.5);
    uvec2 slope = uvec2(clamp(rise / 2.6 + 0.5, 0.0, 1.0) * 255.0 + 0.5);
    return Tuft(at.x | at.y << 16, local.y, yaw8 | height8 << 8 | variant << 16 | tint4 << 20 | rank8 << 24,
                slope.x | slope.y << 8 | temperature8 << 16 | moisture8 << 24);
}

vec3 tuftLocal(Tuft t) { return vec3(float(t.place & 65535u), 0.0, float(t.place >> 16)) * (66.0 / 65535.0) + vec3(-1.0, t.y, -1.0); }

uint tuftVariant(Tuft t) { return (t.packed >> 16) & 15u; }

/** 0 .. 15; of GRASS_SPECIAL the kind. */
uint tuftTint(Tuft t) { return (t.packed >> 20) & 15u; }

/** Slope of the ground along x and z. */
vec2 tuftRise(Tuft t) { return (vec2(float(t.ground & 255u), float((t.ground >> 8) & 255u)) / 255.0 - 0.5) * 2.6; }

uint packTemperature(float temperature) { return uint(clamp((temperature + 20.0) / 51.0, 0.0, 1.0) * 255.0 + 0.5); }

float tuftTemperature(Tuft t) { return float((t.ground >> 16) & 255u) / 255.0 * 51.0 - 20.0; }

/** Number of the mesh (GRASS_VARIANTS). */
uint tuftMesh(Tuft t) {
    uint variant = tuftVariant(t);
    return variant == GRASS_SPECIAL ? GRASS_SPECIAL + 4u * tuftTint(t) + ((t.ground >> 24) & 3u) : variant;
}

/**
 * What grass_cull.comp decides once per frame and tuft for both passes of grass.vert: the depth pass and the shading pass must
 * see exactly the same. 3 words in the visible list.
 */
struct SeenTuft {
    // in the buffer of the tufts, below 2^23
    uint index;

    // 0 .. 1, how far it is trodden down; its change within FLOW_STEP; the direction it lies in
    float lying;
    float change;
    vec2 way;

    // dew (of a piece on the ground: snow) and frost, 0 .. 1, as the bits 16-23 and 24-31 of outKind want them.
    // silted: in bits 0-7 the share of its height that a flood has made muddy
    uint rime;
    bool silted;

    // windForce now (x) and FLOW_STEP ago (y)
    vec2 gust;

    // an animal may shade it
    bool shaded;
};

const float GUST_RANGE = 6.0;
const float LYING_CHANGE_RANGE = 0.25;

uvec3 packSeenTuft(SeenTuft s) {
    float turn = atan(s.way.x, s.way.y) / 6.2831853;
    uint way = uint(fract(turn + 1.0) * 256.0) & 255u;
    uint lying = uint(clamp(s.lying, 0.0, 1.0) * 1023.0 + 0.5) | (s.shaded ? 1024u : 0u) | uint(clamp(s.change / LYING_CHANGE_RANGE, 0.0, 1.0) * 31.0 + 0.5) << 11;
    uvec2 gust = uvec2(clamp(s.gust / GUST_RANGE, 0.0, 1.0) * 65535.0 + 0.5);
    return uvec3(s.index | (s.silted ? 1u << 23 : 0u) | way << 24, lying | s.rime << 16, gust.x | gust.y << 16);
}

SeenTuft unpackSeenTuft(uvec3 words) {
    SeenTuft s;
    s.index = words.x & 0x7FFFFFu;
    s.silted = (words.x >> 23 & 1u) != 0u;
    float turn = (float(words.x >> 24) + 0.5) / 256.0 * 6.2831853;
    s.way = vec2(sin(turn), cos(turn));
    s.lying = float(words.y & 1023u) / 1023.0;
    s.shaded = (words.y & 1024u) != 0u;
    s.change = float((words.y >> 11) & 31u) / 31.0 * LYING_CHANGE_RANGE;
    s.rime = words.y >> 16;
    s.gust = vec2(float(words.z & 65535u), float(words.z >> 16)) / 65535.0 * GUST_RANGE;
    return s;
}

/** Pieces on the ground: of GRASS_SPECIAL everything but the water weed. */
bool tuftPiece(Tuft t) { return tuftVariant(t) == GRASS_SPECIAL && tuftTint(t) != KIND_WEED; }

/** Share of the tufts left at a distance (m). */
float tuftKeep(Tuft t, float d) {
    // pieces: small, far fewer of them, none far away (grass.vert shrinks the last ones)
    if (tuftPiece(t)) return d < PIECES_RADIUS ? mix(1.0, 0.35, smoothstep(5.0, 12.0, d)) : 0.0;
    return d < GRASS_FULL_DENSITY ? 1.0 : pow(GRASS_FULL_DENSITY / d, 1.7);
}

#endif
