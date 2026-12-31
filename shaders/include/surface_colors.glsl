//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// Colour of the bare rock and cover of the snow, shared by the chunks (terrain_shading.glsl) and the far terrain
// (far_terrain.frag). Includers include density.glsl and climate.glsl before.

#ifndef SURFACE_COLORS_GLSL
#define SURFACE_COLORS_GLSL

#include "rime.glsl"

// m at a distance of 1 m that a pixel covers, roughly
const float PIXEL = 0.0013;

/** Extreme altitude, 0 .. 1: storms sweep the snow off the ridges, what stays is packed hard or turned to ice. */
float extremeAltitude(float height) {
    return smoothstep(4000.0, 6000.0, height);
}

bool icyBiome(uint biome) { return biome == BIOME_GLACIER || biome == BIOME_ICE_SHELF; }

// deg C that hot springs warm a lake
const float SPRING_WARMTH = 40.0;

/**
 * Light that comes out of the water of a hot spring, under a sky of brightness 1: blue where it is deep and too hot for life,
 * then green, and yellow to rust-red mats of microbes in the shallows. Some lakes are milky with silica instead.
 */
vec3 springColor(vec2 xz, float depth) {
    float torn = gradientNoise(vec3(xz / 23.0, 3.5), 211u) + 0.5 * gradientNoise(vec3(xz / 7.0, 5.5), 212u);
    float d = depth * (1.0 + 0.5 * torn);
    vec3 color = mix(vec3(0.17, 0.045, 0.012), vec3(0.30, 0.17, 0.018), smoothstep(0.3, 1.1, d));
    color = mix(color, vec3(0.10, 0.20, 0.05), smoothstep(1.3, 2.4, d));
    color = mix(color, vec3(0.02, 0.21, 0.20), smoothstep(2.6, 4.2, d));
    color = mix(color, vec3(0.006, 0.085, 0.21), smoothstep(5.0, 10.0, d));
    vec3 milky = mix(vec3(0.26, 0.31, 0.27), vec3(0.10, 0.27, 0.32), smoothstep(0.4, 4.0, d));
    return mix(color, milky, smoothstep(0.05, 0.20, gradientNoise(vec3(xz / 5200.0, 8.5), 213u)));
}

/** gradientNoise that fades to its mean where a pixel covers a whole cell. cells: size of a pixel in the lattice. */
float seenNoise(vec3 p, uint seed, float cells) {
    if (cells >= 1.2) return 0.0;
    return gradientNoise(p, seed) * (1.0 - smoothstep(0.5, 1.2, cells));
}

/** Rock at p (world): banded and blotchy at the 2 - 20 m scale (beds, weathering). slope: 1 - n.y, pixel: m that a pixel covers there. */
vec3 rockColor(vec3 p, float slope, BiomeSample bs, float pixel) {
    float detail = seenNoise(p * 0.35, 5u, 0.35 * pixel) * 0.5 + 0.5;
    float bands = seenNoise(vec3(p.x * 0.02, p.y * 0.35, p.z * 0.02), 108u, 0.35 * pixel) * 0.5 + 0.5;
    float outcrop = seenNoise(p * 0.04, 109u, 0.04 * pixel) * 0.5 + 0.5;
    vec3 rockTint = mix(vec3(0.30, 0.29, 0.28), vec3(0.47, 0.43, 0.38), detail * 0.6 + bands * 0.4);
    rockTint *= mix(vec3(1.06, 0.98, 0.90), vec3(0.94, 0.98, 1.04), outcrop);

    // steep faces: dark where the water runs down, pale and rusty where slabs broke off, also seen from far away
    float face = smoothstep(0.5, 0.8, slope);
    if (face > 0.0) {
        float run = seenNoise(vec3(p.x / 17.0, p.y / 170.0, p.z / 17.0), 202u, pixel / 17.0) + 0.5 * seenNoise(vec3(p.x / 5.0, p.y / 60.0, p.z / 5.0), 203u, pixel / 5.0);
        float scar = seenNoise((p + 9.0 * run) / vec3(60.0, 85.0, 60.0), 204u, pixel / 60.0);
        rockTint *= mix(vec3(1.0), vec3(0.42, 0.43, 0.46), face * smoothstep(0.05, 0.42, run));
        rockTint *= mix(vec3(1.0), vec3(1.28, 1.12, 0.92), face * smoothstep(0.12, 0.2, scar));
    }
    float badlands = badlandsWeight(bs);
    if (badlands > 0.0) { // flat beds of red, orange and pale rock
        float bed = p.y * 0.22 + 0.6 * seenNoise(p / 60.0, 156u, pixel / 60.0);
        float hue = seenNoise(vec3(0.5, bed, 0.5), 157u, 0.22 * pixel) * 0.5 + 0.5;
        vec3 red = mix(vec3(0.40, 0.14, 0.07), vec3(0.62, 0.30, 0.15), smoothstep(0.3, 0.6, hue));
        red = mix(red, vec3(0.72, 0.56, 0.42), smoothstep(0.66, 0.72, hue));
        rockTint = mix(rockTint, red * (0.85 + 0.3 * detail), badlands);
    }

    // black lava, pale limestone
    float lava = groundShare(bs, BIOME_VOLCANIC), limestone = groundShare(bs, BIOME_KARST);
    rockTint = mix(rockTint, mix(vec3(0.080, 0.075, 0.076), vec3(0.135, 0.108, 0.098), detail * 0.5 + outcrop * 0.5), lava);
    rockTint = mix(rockTint, mix(vec3(0.42, 0.42, 0.39), vec3(0.62, 0.60, 0.55), detail * 0.4 + bands * 0.6), limestone);
    return rockTint;
}

/** 0 .. 1, how far lava has melted the snow and the ice at p (world); farther away patches of them are left. heat: SurfaceSample.heat */
float meltedShare(vec3 p, float heat, float pixel) {
    if (heat <= 0.0) return 0.0;
    float torn = seenNoise(vec3(p.xz / 11.0, 9.3), 163u, pixel / 11.0) + 0.5 * seenNoise(vec3(p.xz / 3.0, 9.6), 164u, pixel / 3.0);
    return smoothstep(0.10, 0.45, heat + 0.35 * torn);
}

bool whiteGround(uint biome) { return biome == BIOME_SNOW || biome == BIOME_EXTREME || icyBiome(biome); }

/** Where the ground itself is snow or ice, black rock comes out beside lava: the two largest shares of the three. melted: meltedShare */
BiomeSample meltedGround(BiomeSample bs, float melted) {
    float first = (1.0 - bs.blend) * (whiteGround(bs.primary) ? 1.0 - melted : 1.0);
    float second = bs.blend * (whiteGround(bs.secondary) ? 1.0 - melted : 1.0);
    float rock = 1.0 - first - second;
    if (rock <= min(first, second)) return bs;
    if (second > first) {
        bs.primary = bs.secondary;
        first = second;
    }
    bs.secondary = BIOME_VOLCANIC;
    bs.blend = rock / (first + rock);
    if (bs.blend > 0.5) {
        bs.secondary = bs.primary;
        bs.primary = BIOME_VOLCANIC;
        bs.blend = 1.0 - bs.blend;
    }
    return bs;
}

/**
 * Snow at p (world), in cold places on anything but cliffs. x: its share of the ground, y: share of blue ice in it.
 * melted: meltedShare
 */
vec2 snowOnGround(vec3 p, float slope, BiomeSample bs, float pixel, float melted) {
    float extreme = extremeAltitude(p.y);
    float snowCover = smoothstep(-6.0, -11.0, bs.temperature);
    float ice = 0.0;

    // the trees of the taiga keep the snow, the ground of the volcanoes is warm
    float warmth = smoothstep(0.35, 0.65, seenNoise(vec3(p.xz / 26.0, 9.8), 162u, pixel / 26.0) * 0.5 + 0.5 + 0.25 * slope);
    snowCover = max(snowCover, 0.92 * groundShare(bs, BIOME_SNOWY_TAIGA));
    snowCover *= 1.0 - groundShare(bs, BIOME_VOLCANIC) * mix(0.75, 1.0, warmth);

    snowCover *= 1.0 - melted;

    // too dry for more than patches in the polar deserts
    if (snowCover > 0.0) {
        float bare = (bs.primary == BIOME_POLAR_DESERT ? 1.0 - bs.blend : 0.0) + (bs.secondary == BIOME_POLAR_DESERT ? bs.blend : 0.0);
        if (bare > 0.0) snowCover *= 1.0 - bare * smoothstep(-0.30, 0.05, seenNoise(vec3(p.xz / 34.0, 8.3), 158u, pixel / 34.0) + 0.4 * seenNoise(vec3(p.xz / 7.0, 8.7), 159u, pixel / 7.0));
    }
    if (snowCover > 0.0) {
        // the wind leaves the snow in the hollows of the extreme heights, the rest is rock and ice
        float swept = extreme * (0.5 + 0.5 * seenNoise(p / vec3(70.0, 35.0, 40.0), 152u, pixel / 40.0) + 0.25 * seenNoise(p / 9.0, 153u, pixel / 9.0));
        snowCover *= 1.0 - smoothstep(0.55, 0.75, slope + 0.55 * max(swept - 0.25, 0.0));
        ice = extreme * smoothstep(0.45, 0.62, seenNoise(p / vec3(55.0, 90.0, 35.0), 154u, pixel / 45.0) * 0.5 + 0.5 + 0.25 * slope);

        // glaciers and ice shelves: blue ice where the wind keeps the snow away and along the crevasses
        float glacier = (icyBiome(bs.primary) ? 1.0 - bs.blend : 0.0) + (icyBiome(bs.secondary) ? bs.blend : 0.0);
        if (glacier > 0.0) {
            float crevasse = pixel > 5.0 ? 0.0 : (1.0 - smoothstep(0.0, 0.06, abs(gradientNoise(vec3(p.x / 70.0, 7.9, p.z / 26.0), 160u)))) * smoothstep(5.0, 2.0, pixel);
            float blown = smoothstep(0.02, 0.30, seenNoise(vec3(p.xz / 48.0, 9.4), 161u, pixel / 48.0));
            ice = max(ice, glacier * max(0.9 * crevasse, 0.8 * blown));
        }
    }
    return vec2(snowCover, ice * (1.0 - melted));
}

/** 0 .. 1, ground that is always wet. */
float swampy(BiomeSample bs) {
    return bs.primary == BIOME_SWAMP || bs.primary == BIOME_PEAT_BOG || bs.primary == BIOME_MANGROVE ? 1.0 - bs.blend : 0.0;
}

/** 0 .. 1, the film of water that stands in patches on level ground of the swamps. p: world, up: height of the normal */
float swampFilm(vec3 p, float up) { return smoothstep(0.95, 0.99, up) * smoothstep(0.0, 0.3, gradientNoise(p / 6.0, 188u)); }

const vec3 RIME_ALBEDO = vec3(0.62, 0.67, 0.74);

/** Colour of ground with plants on it under dew or white rime. cover: TREE_COVER there, fall: rimeFall, less where rain has wetted it, cloudy: rimeClouds */
vec3 rimed(vec3 tint, BiomeSample bs, float cover, float fall, float cloudy) {
    vec2 rime = rimeAt(bs.temperature, bs.humidity * (1.0 - 0.5 * cover), fall, cloudy);
    return mix(mix(tint, vec3(0.36, 0.40, 0.39), 0.20 * rime.x), RIME_ALBEDO, 0.45 * rime.y);
}

/** 0 .. 1, how much of the fallen leaves between the plants is RIME_ALBEDO: less than of the ground beside them. As rimed */
float rimeOnLeaves(BiomeSample bs, float cover, float fall, float cloudy) {
    return 0.32 * rimeAt(bs.temperature, bs.humidity * (1.0 - 0.5 * cover), fall, cloudy).y;
}

#endif
