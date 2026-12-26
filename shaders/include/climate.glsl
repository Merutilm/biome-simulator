//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Climate and biomes: GPU mirror of src/terrain/Climate.hpp (keep in sync), plus per-biome ground and grass data.
// Requires density.glsl (fbm).

#ifndef CLIMATE_GLSL
#define CLIMATE_GLSL

const uint BIOME_OCEAN = 0u;
const uint BIOME_COAST = 1u;
const uint BIOME_RAINFOREST = 2u;
const uint BIOME_SAVANNA = 3u;
const uint BIOME_DESERT = 4u;
const uint BIOME_TEMPERATE = 5u;
const uint BIOME_GRASSLAND = 6u;
const uint BIOME_SWAMP = 7u;
const uint BIOME_CONIFEROUS = 8u;
const uint BIOME_TUNDRA = 9u;
const uint BIOME_ALPINE = 10u;
const uint BIOME_SNOW = 11u;
const uint BIOME_EXTREME = 12u;
const uint BIOME_AUTUMN = 13u;
const uint BIOME_CHERRY = 14u;
const uint BIOME_BADLANDS = 15u;
const uint BIOME_BAMBOO = 16u;
const uint BIOME_LAVENDER = 17u;

struct BiomeSample {
    uint primary;
    uint secondary;
    float blend;       // weight of the secondary (0 .. 0.5)
    float temperature;
    float humidity;
};

const vec3 CLIMATE_POINTS[13] = vec3[13](
    vec3(float(BIOME_RAINFOREST), 27.0, 0.85),
    vec3(float(BIOME_SAVANNA), 26.0, 0.42),
    vec3(float(BIOME_DESERT), 28.0, 0.10),
    vec3(float(BIOME_TEMPERATE), 13.0, 0.70),
    vec3(float(BIOME_GRASSLAND), 14.0, 0.32),
    vec3(float(BIOME_CONIFEROUS), 2.0, 0.62),
    vec3(float(BIOME_TUNDRA), -6.0, 0.35),
    vec3(float(BIOME_SNOW), -15.0, 0.5),
    vec3(float(BIOME_AUTUMN), 7.0, 0.48),
    vec3(float(BIOME_CHERRY), 17.0, 0.53),
    vec3(float(BIOME_BADLANDS), 20.0, 0.12),
    vec3(float(BIOME_BAMBOO), 21.0, 0.70),
    vec3(float(BIOME_LAVENDER), 20.0, 0.32)
);

BiomeSample biomeSample(float height, float upY, float temperatureSea, float hum) {
    float tEff = temperatureSea - 0.0065 * max(height, 0.0);
    float d0 = 1e9, d1 = 1e9;
    uint b0 = BIOME_GRASSLAND, b1 = BIOME_GRASSLAND;
    for (int i = 0; i < CLIMATE_POINTS.length(); ++i) {
        uint b = uint(CLIMATE_POINTS[i].x);
        float dt = (tEff - CLIMATE_POINTS[i].y) / 20.0, dh = (hum - CLIMATE_POINTS[i].z) / 0.35;
        float d = sqrt(dt * dt + dh * dh);
        if (d < d0) {
            d1 = d0; b1 = b0; d0 = d; b0 = b;
        } else if (d < d1) {
            d1 = d; b1 = b;
        }
    }
    BiomeSample s = BiomeSample(b0, b1, 0.5 * (1.0 - smoothstep(0.0, 0.22, d1 - d0)), tEff, hum);

    uint rule = BIOME_OCEAN;
    float w = 0.0;
    float c = 1.0 - smoothstep(1.5, 3.5, height);
    if (c > w) { w = c; rule = BIOME_COAST; }
    c = 1.0 - smoothstep(-3.0, -1.0, height);
    if (c > w) { w = c; rule = BIOME_OCEAN; }
    c = smoothstep(0.62, 0.5, upY) * smoothstep(15.0, 30.0, height);
    if (c > w) { w = c; rule = BIOME_ALPINE; }
    c = swampWeight(height, temperatureSea, hum);
    if (c > w) { w = c; rule = BIOME_SWAMP; }
    c = smoothstep(7800.0, 8200.0, height);
    if (c > w) { w = c; rule = BIOME_EXTREME; }
    if (w >= 0.5) {
        s.secondary = s.primary;
        s.primary = rule;
        s.blend = 1.0 - w;
    } else if (w > 0.0) {
        s.secondary = rule;
        s.blend = w;
    }
    return s;
}

BiomeSample biomeSample(vec2 xz, float height, float upY, uint seed) {
    return biomeSample(height, upY, climateTemperatureSea(xz, seed), climateHumidity(xz, seed));
}

// ---------------- grass (per biome) ----------------
// tufts per m^2 at full density (generation density; the cull pass thins with distance)
const float GRASS_DENSITY[18] = float[18](0.0, 4.0, 30.0, 30.0, 0.6, 14.0, 40.0, 16.0, 9.0, 30.0, 7.0, 0.0, 0.0, 9.0, 26.0, 0.8, 2.5, 34.0);
// typical tuft height (m)
const float GRASS_HEIGHT[18] = float[18](0.0, 0.32, 0.75, 0.7, 0.28, 0.38, 0.55, 0.8, 0.3, 0.24, 0.2, 0.0, 0.0, 0.36, 0.34, 0.26, 0.4, 0.62);
// tree cover seen from afar (0 .. 1): the ground turns into canopy where tree placement ends
const float TREE_COVER[18] = float[18](0.0, 0.08, 1.0, 0.12, 0.02, 0.9, 0.03, 0.55, 0.9, 0.06, 0.03, 0.0, 0.0, 0.85, 0.55, 0.01, 0.95, 0.03);

const uint GRASS_SEA = 11u; // tuft variant, also in grass.vert
const uint GRASS_LAVENDER = 12u;

/**
 * Grass tuft variants (GrassField / generateGrassTuft): 0-3 meadow (fresh, deep, dry, olive), 4 savanna (tall,
 * golden), 5 tundra (short, brown-olive), 6 reed, 7 fern, 8-10 flowering, 11 seagrass, 12 lavender. r: uniform random in [0, 1).
 */
uint grassVariant(uint biome, float r) {
    switch (biome) {
        case BIOME_RAINFOREST: return r < 0.6 ? 7u : (r < 0.85 ? 1u : 3u);
        case BIOME_SAVANNA: return r < 0.8 ? 4u : 2u;
        case BIOME_DESERT:
        case BIOME_BADLANDS: return 4u;
        case BIOME_AUTUMN: return r < 0.25 ? 7u : (r < 0.65 ? 2u : 3u);
        case BIOME_CHERRY: return r < 0.7 ? 0u : 1u;
        case BIOME_BAMBOO: return r < 0.6 ? 7u : 1u;
        case BIOME_LAVENDER: return r < 0.85 ? GRASS_LAVENDER : 2u;
        case BIOME_TEMPERATE: return r < 0.35 ? 7u : uint(r * 40.0) % 4u;
        case BIOME_SWAMP: return r < 0.65 ? 6u : (r < 0.85 ? 1u : 3u);
        case BIOME_CONIFEROUS: return r < 0.45 ? 7u : (r < 0.8 ? 1u : 3u);
        case BIOME_TUNDRA: return r < 0.75 ? 5u : 3u;
        case BIOME_ALPINE: return r < 0.6 ? 5u : 3u;
        case BIOME_COAST: return r < 0.6 ? 4u : 3u;
        default: return uint(r * 40.0) % 4u;
    }
}

// ---------------- ground ----------------
vec3 canopyColor(uint biome) {
    if (biome == BIOME_CONIFEROUS) return vec3(0.045, 0.085, 0.045);
    if (biome == BIOME_RAINFOREST) return vec3(0.05, 0.11, 0.035);
    if (biome == BIOME_AUTUMN) return vec3(0.23, 0.095, 0.025);
    if (biome == BIOME_CHERRY) return vec3(0.46, 0.33, 0.35);
    if (biome == BIOME_BAMBOO) return vec3(0.12, 0.17, 0.045);
    return vec3(0.07, 0.12, 0.04);
}

/** Share of the badlands at a point; the cliffs there count as alpine rock, with the climate's biome in second place. */
float badlandsWeight(BiomeSample s) {
    if (s.primary == BIOME_BADLANDS) return 1.0 - s.blend;
    if (s.secondary != BIOME_BADLANDS) return 0.0;
    return s.primary == BIOME_ALPINE ? 1.0 : s.blend;
}

/** Noise terms of biomeGround at one point: the same for every biome. */
struct GroundNoise {
    float clumps; // 4 m clumps
    float dry;    // 60 m dry patches
    float speck;  // fine speckle, near the camera only
};

GroundNoise groundNoise(vec3 p, float relDistance) {
    GroundNoise noise;
    noise.clumps = gradientNoise(vec3(p.xz * 0.25, 1.7), 102u) * 0.5 + 0.5;
    noise.dry = smoothstep(0.05, 0.45, fbm(vec3(p.xz / 60.0, 3.1), 2, 101u));
    float near = 1.0 - smoothstep(20.0, 60.0, relDistance);
    noise.speck = near > 0.0 ? mix(1.0, 0.9 + 0.2 * (gradientNoise(p * 2.0, 103u) * 0.5 + 0.5), near) : 1.0;
    return noise;
}

/** Ground albedo of one biome at p (world), before slope rock / snow / underwater / strata. */
vec3 biomeGround(uint biome, GroundNoise noise, float relDistance) {
    float clumps = noise.clumps, dry = noise.dry, speck = noise.speck;
    vec3 a;
    switch (biome) {
        case BIOME_OCEAN:
        case BIOME_COAST: a = mix(vec3(0.60, 0.54, 0.40), vec3(0.52, 0.47, 0.34), clumps); break;
        case BIOME_RAINFOREST: a = mix(vec3(0.10, 0.15, 0.05), vec3(0.16, 0.12, 0.07), dry * 0.6); break;
        case BIOME_SAVANNA: a = mix(vec3(0.44, 0.37, 0.18), vec3(0.36, 0.33, 0.16), clumps) * mix(1.0, 0.8, dry); break;
        case BIOME_DESERT: a = mix(vec3(0.60, 0.43, 0.26), vec3(0.52, 0.36, 0.21), clumps * 0.7 + dry * 0.3); break;
        case BIOME_TEMPERATE: a = mix(vec3(0.17, 0.25, 0.08), vec3(0.24, 0.18, 0.10), dry * 0.55); break;
        case BIOME_GRASSLAND: a = mix(vec3(0.22, 0.34, 0.10), vec3(0.36, 0.33, 0.16), dry * 0.55); break;
        case BIOME_SWAMP: a = mix(vec3(0.12, 0.15, 0.07), vec3(0.08, 0.09, 0.06), clumps); break;
        case BIOME_CONIFEROUS: a = mix(vec3(0.13, 0.16, 0.08), vec3(0.20, 0.15, 0.10), dry * 0.6); break;
        case BIOME_TUNDRA: a = mix(vec3(0.20, 0.21, 0.12), vec3(0.30, 0.27, 0.17), clumps * 0.7 + dry * 0.3); break;
        case BIOME_ALPINE: a = mix(vec3(0.36, 0.34, 0.31), vec3(0.30, 0.30, 0.20), clumps * 0.5); break;
        case BIOME_AUTUMN: a = mix(vec3(0.33, 0.16, 0.06), vec3(0.24, 0.17, 0.07), clumps * 0.6 + dry * 0.4); break; // fallen leaves

        // petals
        case BIOME_CHERRY: a = mix(vec3(0.18, 0.28, 0.09), vec3(0.46, 0.29, 0.31), smoothstep(0.35, 0.75, clumps) * (1.0 - 0.6 * dry)); break;
        case BIOME_BADLANDS: a = mix(vec3(0.52, 0.24, 0.12), vec3(0.60, 0.34, 0.19), clumps * 0.5 + dry * 0.5); break;

        // dry leaves of the bamboo
        case BIOME_BAMBOO: a = mix(vec3(0.38, 0.32, 0.17), vec3(0.24, 0.21, 0.10), clumps * 0.6 + dry * 0.4); break;

        // from afar the flowers, near the camera the soil between the tufts
        case BIOME_LAVENDER:
            a = mix(mix(vec3(0.25, 0.22, 0.14), vec3(0.21, 0.24, 0.11), clumps),
                    mix(vec3(0.24, 0.17, 0.36), vec3(0.20, 0.21, 0.17), 0.35 * clumps + 0.4 * dry), smoothstep(60.0, 150.0, relDistance));
            break;
        case BIOME_SNOW: a = vec3(0.90, 0.92, 0.96); break;
        default: a = vec3(0.35, 0.33, 0.30); break;
    }
    a *= (0.86 + 0.28 * clumps) * speck;
    // under a grass layer the ground shows through shaded gaps near the camera (blades exist there)
    float grass = clamp(GRASS_DENSITY[biome] / 20.0, 0.0, 1.0) * (1.0 - smoothstep(110.0, 150.0, relDistance));
    a = mix(a, a * vec3(0.45, 0.5, 0.4), 0.6 * grass);
    return a;
}

#endif
