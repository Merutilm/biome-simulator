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

/** Number of the mesh (GRASS_VARIANTS). */
uint tuftMesh(Tuft t) {
    uint variant = tuftVariant(t);
    return variant == GRASS_SPECIAL ? GRASS_SPECIAL + 4u * tuftTint(t) + ((t.ground >> 24) & 3u) : variant;
}

/** Share of the tufts left at a distance (m). */
float tuftKeep(uint variant, float d) {

    // [ground] pieces: other distances

    return d < GRASS_FULL_DENSITY ? 1.0 : pow(GRASS_FULL_DENSITY / d, 1.7);
}

#endif
