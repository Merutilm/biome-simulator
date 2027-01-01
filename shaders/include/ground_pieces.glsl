//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Small pieces that lie on the ground near the camera, tufts of GRASS_SPECIAL (grass_tuft.glsl): which ones, how many, their colours and
// outlines. There is no twin of this on the CPU, the order of the kinds is the one of GroundPiece (GroundMeshes.hpp).
// Requires biome_table.glsl, except for the outlines.

#ifndef GROUND_PIECES_GLSL
#define GROUND_PIECES_GLSL

const uint PIECE_BROWN_LEAVES = 0u;
const uint PIECE_AUTUMN_LEAVES = 1u;
const uint PIECE_GINKGO_LEAVES = 2u;
const uint PIECE_NEEDLES = 3u;
const uint PIECE_TWIGS = 4u;
const uint PIECE_CONES = 5u;
const uint PIECE_NUTS = 6u;
const uint PIECE_PEBBLES = 7u;
const uint PIECE_CHIPS = 8u;
const uint PIECE_SHELLS = 9u;
const uint PIECE_SNAILS = 10u;
const uint PIECE_DRIFT = 11u;
const uint PIECE_PETALS = 12u;
const uint PIECE_BAMBOO_LEAVES = 13u;
const uint PIECE_BARK = 14u;

// outlines of the leaves, bits 12-15 of the kind of a fragment; 14: no leaf
const uint OUTLINE_OVATE = 1u;
const uint OUTLINE_OAK = 2u;
const uint OUTLINE_MAPLE = 3u;
const uint OUTLINE_GINKGO = 4u;
const uint OUTLINE_NEEDLES = 5u;
const uint OUTLINE_PETAL = 6u;
const uint OUTLINE_LANCE = 7u;
const uint OUTLINE_OLIVE = 8u;
const uint OUTLINE_SOLID = 14u;

/** The uv of a leaf on the ground carry a number of their own, 0 .. 15: y + 4 x number. Takes it out of them. */
float pieceLot(inout vec2 uv) {
    float lot = floor((uv.y + 1.0) * 0.25);
    uv.y -= 4.0 * lot;
    return lot;
}

/**
 * Whether the needles of a fallen twig cover a place: each stands at its own angle, has its own length, place and thickness, some are bent,
 * some are lost. x, t: -1 .. 1 across and along the twig, which is a little bent itself
 */
bool needlesCover(float x, float t, float lot, float pixel) {
    const float ROWS = 11.0;
    float bow = (fract(sin(lot * 91.7 + 3.1) * 437.58) - 0.5) * 0.7 * (1.0 - t * t);
    float off = x - bow, across = abs(off), side = off < 0.0 ? 1.0 : 0.0;
    if (across < 0.035 + 0.5 * pixel) return abs(t) < 0.96;

    // up to the edge of the diamond
    float reach = 0.97 * (1.0 - abs(t)) - bow * sign(off);
    if (pixel > 0.20) return across < 0.8 * reach;
    float row = ROWS * t;
    [[dont_unroll]] for (float k = floor(row - 6.6 * across) - 1.0; k < row + 0.5; k += 1.0) {
        float number = k + 61.0 * side + 127.0 * lot;
        vec4 dice = fract(sin(number * vec4(12.99, 78.23, 37.72, 51.13)) * vec4(437.58, 226.14, 143.31, 331.77));
        float slope = mix(1.5, 5.4, dice.x), bent = dice.w < 0.35 ? (dice.w - 0.175) * 8.0 : 0.0;

        // where it is at this distance from the twig; rows are 6 mm apart, the needles 40 mm long
        float away = row - k - 0.5 - 0.9 * (dice.y - 0.5) - across * (slope + bent * across);
        float thick = mix(0.08, 0.15, dice.z) * sqrt(1.0 + 0.0225 * slope * slope) + 0.3 * ROWS * pixel;
        float lengthOf = fract(dice.y * 17.0 + dice.z) < 0.12 ? 0.0 : mix(0.45, 1.0, fract(dice.x * 9.0 + dice.w));
        if (abs(away) < thick * (1.0 - 0.6 * smoothstep(0.7, 1.0, across / max(reach * lengthOf, 1e-3))) && across < reach * lengthOf) return true;
    }
    return false;
}

/**
 * Whether a leaf covers a place in its diamond. uv: x across -1 .. 1, y along 0 (stalk) .. 1 (tip), lot: its number (pieceLot), pixel: size of a pixel in it.
 * Far away the notches are finer than the pixels: the leaf stays whole there
 */
bool leafCovers(uint outline, vec2 uv, float lot, float pixel) {
    float t = 2.0 * uv.y - 1.0, x = abs(uv.x), round = sqrt(max(1.0 - t * t, 0.0));
    float fine = 1.0 - smoothstep(0.10, 0.30, pixel);
    if (outline == OUTLINE_NEEDLES) return needlesCover(uv.x, t, lot, pixel);
    if (outline != OUTLINE_PETAL && x < 0.05 + 0.5 * pixel) return true;
    switch (outline) {
        case OUTLINE_OAK: return x < 0.60 * round * (1.0 - 0.32 * fine * (0.5 + 0.5 * cos(13.0 * t + 1.0)));
        case OUTLINE_MAPLE: {
            // five lobes around the end of the stalk
            vec2 q = vec2(uv.x, t + 0.25);
            float a = atan(q.x, q.y);
            return length(q) < mix(0.50, 0.30 + 0.50 * pow(abs(cos(2.4 * a)), 1.6), fine) + 0.10 * cos(a);
        }
        case OUTLINE_GINKGO: {
            vec2 q = vec2(uv.x, t + 0.95);
            float a = atan(x, max(q.y, 1e-3));
            return length(q) < 1.18 + 0.05 * fine * sin(26.0 * a) - 0.5 * fine * (1.0 - smoothstep(0.0, 0.10, a)) && a < 0.76 && q.y > 0.25;
        }
        case OUTLINE_PETAL: return x * x + t * t < 0.40 && !(t > 0.35 && x < 0.6 * (t - 0.35));
        case OUTLINE_OLIVE: return x < 0.24 * round * (1.0 - 0.15 * t);
        case OUTLINE_LANCE: return x < 0.85 * round * (1.0 - 0.45 * t);

        // pointed: a round tip would reach beyond the diamond, whose straight edges would be seen
        default: return x < 0.52 * round * round * (1.0 - 0.20 * t);
    }
}

#ifdef BIOME_TABLE_GLSL

/** Snow that lies around a piece on the ground, 0 .. 1: snowLoad (climate.glsl) in the middle of a biome, where no wind takes it. */
float pieceSnow(uint biome, float temperature) {
    if (biome == BIOME_VOLCANIC || biome == BIOME_POLAR_DESERT) return 0.0;
    float cover = max(1.0 - smoothstep(-11.0, -6.0, temperature), biome == BIOME_SNOWY_TAIGA ? 0.92 : 0.0);
    return cover * smoothstep(-0.5, 0.2, 2.0 * cover - 1.0);
}

/** Pieces (clusters of a few) per m^2 on the ground of a biome. */
float pieceDensity(uint biome) {
    switch (biome) {
        case BIOME_AUTUMN:
        case BIOME_GINKGO:
        case BIOME_CHERRY:
        case BIOME_BAMBOO: return 14.0;
        case BIOME_BIRCH:
        case BIOME_CONIFEROUS:
        case BIOME_REDWOOD:
        case BIOME_GRAVEL_DESERT:
        case BIOME_ALPINE: return 12.0;
        case BIOME_TEMPERATE:
        case BIOME_DRY_FOREST:
        case BIOME_POLAR_DESERT:
        case BIOME_VOLCANIC: return 10.0;
        case BIOME_RAINFOREST:
        case BIOME_CLOUD_FOREST:
        case BIOME_TEMPERATE_RAINFOREST: return 5.0;
        case BIOME_MOSS_FOREST:
        case BIOME_MEDITERRANEAN:
        case BIOME_KARST:
        case BIOME_CORAL_COAST:
        case BIOME_BADLANDS: return 5.0;
        case BIOME_COAST:
        case BIOME_BLACK_BEACH:
        case BIOME_MANGROVE:
        case BIOME_CANYON:
        case BIOME_CACTUS_DESERT:
        case BIOME_RED_SAVANNA: return 4.0;
        case BIOME_SWAMP:
        case BIOME_SNOWY_TAIGA:
        case BIOME_BAOBAB:
        case BIOME_SAVANNA:
        case BIOME_TUNDRA:
        case BIOME_MOSS_TUNDRA:
        case BIOME_TERRACE_STEPPE: return 1.8;
        case BIOME_HEATH:
        case BIOME_OASIS:
        case BIOME_REEDS:
        case BIOME_PEAT_BOG:
        case BIOME_HOT_SPRINGS:
        case BIOME_DESERT: return 0.9;
        case BIOME_DUNES: return 0.25;
        default: return 0.0;
    }
}

/** PIECE_* on the ground of a biome. lot: 0 .. 1 */
uint groundPieceKind(uint biome, float lot) {
    switch (biome) {
        case BIOME_AUTUMN: return lot < 0.82 ? PIECE_AUTUMN_LEAVES : lot < 0.92 ? PIECE_TWIGS : PIECE_NUTS;
        case BIOME_GINKGO: return lot < 0.88 ? PIECE_GINKGO_LEAVES : PIECE_TWIGS;
        case BIOME_CHERRY: return lot < 0.86 ? PIECE_PETALS : lot < 0.94 ? PIECE_BROWN_LEAVES : PIECE_TWIGS;
        case BIOME_BAMBOO: return lot < 0.88 ? PIECE_BAMBOO_LEAVES : PIECE_BARK;
        case BIOME_BIRCH: return lot < 0.68 ? PIECE_AUTUMN_LEAVES : lot < 0.86 ? PIECE_TWIGS : PIECE_BARK;
        case BIOME_CONIFEROUS:
        case BIOME_REDWOOD:
        case BIOME_SNOWY_TAIGA: return lot < 0.42 ? PIECE_NEEDLES : lot < 0.60 ? PIECE_CONES : lot < 0.80 ? PIECE_TWIGS : lot < 0.90 ? PIECE_BARK : PIECE_CHIPS;
        case BIOME_TEMPERATE: return lot < 0.62 ? PIECE_BROWN_LEAVES : lot < 0.76 ? PIECE_TWIGS : lot < 0.87 ? PIECE_NUTS : lot < 0.94 ? PIECE_BARK : PIECE_PEBBLES;
        case BIOME_RAINFOREST:
        case BIOME_CLOUD_FOREST:
        case BIOME_TEMPERATE_RAINFOREST:
        case BIOME_MOSS_FOREST: return lot < 0.60 ? PIECE_BROWN_LEAVES : lot < 0.82 ? PIECE_TWIGS : lot < 0.90 ? PIECE_SNAILS : PIECE_BARK;
        case BIOME_DRY_FOREST:
        case BIOME_BAOBAB: return lot < 0.58 ? PIECE_BROWN_LEAVES : lot < 0.80 ? PIECE_TWIGS : PIECE_CHIPS;
        case BIOME_SWAMP:
        case BIOME_PEAT_BOG:
        case BIOME_REEDS: return lot < 0.45 ? PIECE_BROWN_LEAVES : lot < 0.85 ? PIECE_TWIGS : PIECE_SNAILS;
        case BIOME_MANGROVE: return lot < 0.40 ? PIECE_BROWN_LEAVES : lot < 0.70 ? PIECE_DRIFT : PIECE_SNAILS;
        case BIOME_COAST: return lot < 0.34 ? PIECE_SHELLS : lot < 0.48 ? PIECE_SNAILS : lot < 0.74 ? PIECE_PEBBLES : PIECE_DRIFT;
        case BIOME_CORAL_COAST: return lot < 0.40 ? PIECE_SHELLS : lot < 0.60 ? PIECE_SNAILS : lot < 0.82 ? PIECE_CHIPS : PIECE_DRIFT;
        case BIOME_BLACK_BEACH: return lot < 0.60 ? PIECE_PEBBLES : lot < 0.72 ? PIECE_SHELLS : PIECE_DRIFT;
        case BIOME_MEDITERRANEAN:
        case BIOME_KARST: return lot < 0.52 ? PIECE_CHIPS : lot < 0.74 ? PIECE_BROWN_LEAVES : lot < 0.90 ? PIECE_TWIGS : PIECE_SNAILS;
        case BIOME_GRAVEL_DESERT:
        case BIOME_OASIS: return lot < 0.75 ? PIECE_PEBBLES : PIECE_CHIPS;
        case BIOME_CACTUS_DESERT:
        case BIOME_RED_SAVANNA:
        case BIOME_SAVANNA:
        case BIOME_TERRACE_STEPPE: return lot < 0.55 ? PIECE_CHIPS : lot < 0.72 ? PIECE_PEBBLES : PIECE_TWIGS;
        case BIOME_HEATH:
        case BIOME_TUNDRA:
        case BIOME_MOSS_TUNDRA: return lot < 0.62 ? PIECE_PEBBLES : PIECE_TWIGS;
        default: return lot < 0.78 ? PIECE_CHIPS : PIECE_PEBBLES;
    }
}

/** Light that a fallen leaf reflects. lot: 0 .. 1 */
vec3 fallenLeafColor(uint biome, float lot) {
    switch (biome) {
        case BIOME_AUTUMN: return lot < 0.45 ? mix(vec3(0.33, 0.055, 0.025), vec3(0.40, 0.13, 0.03), lot * 2.2) : mix(vec3(0.42, 0.21, 0.04), vec3(0.20, 0.10, 0.05), (lot - 0.45) * 1.8);
        case BIOME_GINKGO: return mix(vec3(0.52, 0.38, 0.05), vec3(0.42, 0.29, 0.06), lot);
        case BIOME_BIRCH: return mix(vec3(0.28, 0.225, 0.09), vec3(0.15, 0.115, 0.065), lot);
        case BIOME_CHERRY: return mix(vec3(0.24, 0.12, 0.06), vec3(0.18, 0.12, 0.06), lot);
        case BIOME_BAMBOO: return mix(vec3(0.40, 0.33, 0.17), vec3(0.27, 0.21, 0.11), lot);
        case BIOME_CONIFEROUS:
        case BIOME_REDWOOD:
        case BIOME_SNOWY_TAIGA: return mix(vec3(0.125, 0.096, 0.056), vec3(0.075, 0.062, 0.042), lot);
        case BIOME_RAINFOREST:
        case BIOME_CLOUD_FOREST:
        case BIOME_SWAMP:
        case BIOME_MANGROVE: return mix(vec3(0.145, 0.100, 0.066), vec3(0.20, 0.160, 0.090), lot);
        default: return mix(vec3(0.185, 0.142, 0.080), vec3(0.090, 0.072, 0.048), lot);
    }
}

/** Colour of loose stones on the ground of a biome. */
vec3 looseStoneColor(uint biome, float lot) {
    switch (biome) {
        case BIOME_CANYON:
        case BIOME_BADLANDS:
        case BIOME_RED_SAVANNA: return mix(vec3(0.42, 0.19, 0.11), vec3(0.50, 0.34, 0.24), lot);
        case BIOME_DESERT:
        case BIOME_GRAVEL_DESERT:
        case BIOME_DUNES:
        case BIOME_CACTUS_DESERT:
        case BIOME_SAVANNA:
        case BIOME_BAOBAB:
        case BIOME_TERRACE_STEPPE:
        case BIOME_OASIS: return mix(vec3(0.44, 0.33, 0.23), vec3(0.33, 0.27, 0.22), lot);
        case BIOME_VOLCANIC:
        case BIOME_BLACK_BEACH: return mix(vec3(0.050, 0.046, 0.046), vec3(0.105, 0.080, 0.072), lot);
        case BIOME_KARST:
        case BIOME_MEDITERRANEAN:
        case BIOME_CORAL_COAST:
        case BIOME_HOT_SPRINGS: return mix(vec3(0.56, 0.53, 0.47), vec3(0.44, 0.42, 0.37), lot);
        default: return lot < 0.7 ? mix(vec3(0.30, 0.29, 0.27), vec3(0.22, 0.215, 0.21), lot) : mix(vec3(0.38, 0.33, 0.28), vec3(0.30, 0.24, 0.20), lot);
    }
}

/** OUTLINE_* of the leaves of a kind of piece. mesh: number of its mesh */
uint pieceOutline(uint kind, uint biome, uint mesh) {
    switch (kind) {
        case PIECE_BROWN_LEAVES: return biome == BIOME_TEMPERATE && mesh < 2u ? OUTLINE_OAK : biome == BIOME_MEDITERRANEAN ? OUTLINE_OLIVE : OUTLINE_OVATE;
        case PIECE_AUTUMN_LEAVES: return biome == BIOME_AUTUMN && mesh < 3u ? OUTLINE_MAPLE : OUTLINE_OVATE;
        case PIECE_GINKGO_LEAVES: return OUTLINE_GINKGO;
        case PIECE_NEEDLES: return OUTLINE_NEEDLES;
        case PIECE_PETALS: return OUTLINE_PETAL;
        case PIECE_BAMBOO_LEAVES: return OUTLINE_LANCE;
        default: return OUTLINE_SOLID;
    }
}

/** Colour of a vertex of a piece. own: that of its mesh; the leaves and stones there are grey, 0.5 where they are plain */
vec3 pieceColor(uint kind, uint biome, bool leaf, vec3 own, float lot) {
    if (kind == PIECE_PETALS) return mix(vec3(0.78, 0.50, 0.55), vec3(0.72, 0.60, 0.60), lot) * own.g;
    if (leaf) return fallenLeafColor(biome, lot) * (2.0 * own.g);
    if (kind == PIECE_PEBBLES || kind == PIECE_CHIPS) return looseStoneColor(biome, lot) * (2.0 * own.g);
    return own * (0.75 + 0.5 * lot);
}

#endif

#endif
