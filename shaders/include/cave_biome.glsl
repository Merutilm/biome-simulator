//
// Created by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-30.
//
// The biomes of the caves: GPU mirror of src/terrain/CaveBiome.hpp (keep in sync).
// Includers: density.glsl, climate.glsl before.

#ifndef CAVE_BIOME_GLSL
#define CAVE_BIOME_GLSL

// shares of the cave biomes at one point, 1 in all
struct CaveShares {
    float dripstone;
    float granite;
    float crystal;
    float basalt;
    float lava;
    float hall;
    float mushroom;
    float ice;
    float mine;
};

// what the ground above decides about a cave
struct CaveSurroundings {
    float temperature;
    float humidity;
    float volcanic;
    float young;
};

const CaveShares NO_CAVE = CaveShares(0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);

// height: of the ground above the cave (m)
CaveSurroundings caveSurroundings(float temperatureSea, float humidity, BiomeZone zone, float height) {
    return CaveSurroundings(temperatureSea - 0.0065 * max(height, 0.0), humidity, volcanicShare(zone), flagShare(zone, ZONE_YOUNG));
}

// makes room for a biome with this weight (0 .. 1) over the ones that are there
void uncover(inout CaveShares s, float weight) {
    float rest = 1.0 - weight;
    s = CaveShares(s.dripstone * rest, s.granite * rest, s.crystal * rest, s.basalt * rest, s.lava * rest, s.hall * rest, s.mushroom * rest, s.ice * rest,
                   s.mine * rest);
}

// depth: of p below the ground (m)
CaveShares caveShares(vec3 p, float depth, CaveSurroundings above, uint seed) {
    // the rock: limestone over granite over basalt, with massifs of granite and old lava flows in between
    float below = -p.y + 300.0 * gradientNoise(p / 900.0, 51u);
    float intrusion = gradientNoise(p / 3000.0, seed + 170u);
    CaveShares s = NO_CAVE;
    s.basalt = max(max(above.young, smoothstep(5600.0, 6400.0, below)), 1.0 - smoothstep(-0.28, -0.20, intrusion));
    s.granite = (1.0 - s.basalt) * max(smoothstep(1200.0, 1800.0, below), smoothstep(0.08, 0.18, intrusion));
    s.dripstone = 1.0 - s.basalt - s.granite;

    // the zones of the vast halls: caveShape
    float hall = smoothstep(0.10, 0.25, gradientNoise(p * (1.0 / 600.0), seed + 129u)) * smoothstep(50.0, 90.0, depth);
    uncover(s, hall);
    s.hall += hall;

    // warm and damp, not far below the forests
    float mushroom = smoothstep(3.0, 9.0, above.temperature) * smoothstep(0.40, 0.60, above.humidity) * smoothstep(20.0, 45.0, depth) *
                     (1.0 - smoothstep(600.0, 900.0, depth)) * (1.0 - above.young);
    if (mushroom > 0.0) mushroom *= smoothstep(0.02, 0.14, gradientNoise(p / 1400.0, seed + 171u));
    uncover(s, mushroom);
    s.mushroom += mushroom;

    float crystal = smoothstep(0.16, 0.28, gradientNoise(p / 1100.0, seed + 172u)) * smoothstep(40.0, 90.0, depth) * (1.0 - smoothstep(7000.0, 8000.0, below));
    uncover(s, crystal);
    s.crystal += crystal;

    float ice = (1.0 - smoothstep(-5.0, -1.0, above.temperature)) * (1.0 - smoothstep(350.0, 500.0, depth));
    uncover(s, ice);
    s.ice += ice;

    // the old mines, and what they broke into
    float mine = depth < MINE_DEPTH + 10.0 ? mineAt(p.xz, seed).share * (1.0 - smoothstep(MINE_DEPTH - 30.0, MINE_DEPTH + 10.0, depth)) : 0.0;
    uncover(s, mine);
    s.mine += mine;

    // below the volcanoes, and more and more toward the mantle
    float fire = gradientNoise(p / 900.0, seed + 173u);
    float limit = mix(0.45, -1.1, smoothstep(4000.0, 10600.0, below));
    float lava = max(above.volcanic * smoothstep(50.0, 90.0, depth) * smoothstep(-0.10, 0.05, fire), smoothstep(limit, limit + 0.12, fire) * (1.0 - max(s.mushroom, s.ice)));
    uncover(s, lava);
    s.lava += lava;
    return s;
}

#endif
