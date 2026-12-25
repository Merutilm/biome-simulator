//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// Terrain density d(p): positive = solid. Mirrors src/terrain/Density.hpp line by line (CPU reference).
// Any change here must be applied there too, or the CPU/GPU validation fails.

#ifndef DENSITY_GLSL
#define DENSITY_GLSL

uint hashLattice(ivec3 c, uint seed) {
    uint h = uint(c.x) * 0x8da6b343u ^ uint(c.y) * 0xd8163841u ^ uint(c.z) * 0xcb1ab31fu ^ seed * 0x165667b1u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return h;
}

float gradDot(uint h, vec3 f) {
    uint axis = h % 3u;
    vec3 g = vec3(((h >> 2) & 1u) == 1u ? 1.0 : -1.0, ((h >> 3) & 1u) == 1u ? 1.0 : -1.0,
                  ((h >> 4) & 1u) == 1u ? 1.0 : -1.0);
    if (axis == 0u) g.x = 0.0;
    else if (axis == 1u) g.y = 0.0;
    else g.z = 0.0;
    return g.x * f.x + g.y * f.y + g.z * f.z;
}

float gradientNoise(vec3 p, uint seed) {
    vec3 fl = floor(p);
    ivec3 i = ivec3(fl);
    vec3 f = p - fl;
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);

    float n000 = gradDot(hashLattice(i + ivec3(0, 0, 0), seed), f - vec3(0, 0, 0));
    float n100 = gradDot(hashLattice(i + ivec3(1, 0, 0), seed), f - vec3(1, 0, 0));
    float n010 = gradDot(hashLattice(i + ivec3(0, 1, 0), seed), f - vec3(0, 1, 0));
    float n110 = gradDot(hashLattice(i + ivec3(1, 1, 0), seed), f - vec3(1, 1, 0));
    float n001 = gradDot(hashLattice(i + ivec3(0, 0, 1), seed), f - vec3(0, 0, 1));
    float n101 = gradDot(hashLattice(i + ivec3(1, 0, 1), seed), f - vec3(1, 0, 1));
    float n011 = gradDot(hashLattice(i + ivec3(0, 1, 1), seed), f - vec3(0, 1, 1));
    float n111 = gradDot(hashLattice(i + ivec3(1, 1, 1), seed), f - vec3(1, 1, 1));

    float x00 = mix(n000, n100, u.x);
    float x10 = mix(n010, n110, u.x);
    float x01 = mix(n001, n101, u.x);
    float x11 = mix(n011, n111, u.x);
    float y0 = mix(x00, x10, u.y);
    float y1 = mix(x01, x11, u.y);
    return mix(y0, y1, u.z);
}

float fbm(vec3 p, int octaves, uint seed) {
    float sum = 0.0;
    float amp = 1.0;
    float norm = 0.0;
    for (int o = 0; o < octaves; ++o) {
        sum += amp * gradientNoise(p, seed + uint(o) * 101u);
        norm += amp;
        amp *= 0.5;
        p *= 2.0;
    }
    return sum / norm;
}

const float MAX_OCEAN_DEPTH = 14600.0; // trench floors; the mantle cavern stays >= 250 m below the seabed

// ---- karst: limestone lowlands get dolines (closed depressions, every LOD); some open into cenote pits (LOD 0) ----
const float KARST_CELL = 300.0;

struct Doline {
    vec2 centre;
    float radius;   // 25 .. 65 m (+ <= 8 m warp: stays inside its cell)
    float depth;    // 8 .. 30 m
    float pitDepth; // 0 (no pit) or 60 .. 500 m
};

bool dolineAt(vec2 xz, uint seed, out Doline dl) {
    ivec2 cell = ivec2(floor(xz / KARST_CELL));
    uint h = hashLattice(ivec3(cell.x, 7, cell.y), seed + 50u);
    dl.centre = (vec2(cell) + 0.25 + 0.5 * vec2(float((h >> 8) & 255u), float((h >> 16) & 255u)) / 255.0) * KARST_CELL;
    dl.radius = 25.0 + 40.0 * float((h >> 24) & 15u) / 15.0;
    dl.depth = 8.0 + 22.0 * float((h >> 4) & 15u) / 15.0;
    dl.pitDepth = (h >> 28) < 6u ? 60.0 + 440.0 * float((h >> 20) & 15u) / 15.0 : 0.0;
    return (h & 255u) < 80u; // ~31% of cells
}

// irregular rim: the distance is measured in a noise-warped plane
vec2 dolineOffset(vec2 xz, vec2 centre, uint seed) {
    return xz - centre + vec2(gradientNoise(vec3(xz / 35.0, 9.5), seed + 51u),
                              gradientNoise(vec3(xz / 35.0, 10.5), seed + 51u)) * 8.0;
}

float karstMask(vec2 xz, float landHeight, uint seed) {
    return smoothstep(4.0, 12.0, landHeight) * smoothstep(-0.1, 0.2, gradientNoise(vec3(xz / 2500.0, 11.5), seed + 52u));
}

// Base surface height from the 2D climate-like parameters (continentalness C, erosion E, weirdness W).
// ---------------- climate fields (src/terrain/Density.hpp) ----------------
float climateTemperatureSea(vec2 xz, uint seed) {
    return 10.0 + 24.0 * clamp(fbm(vec3(xz / 7000.0, 11.5), 3, seed + 70u) * 1.7, -1.0, 1.0);
}

float climateHumidity(vec2 xz, uint seed) {
    return clamp(0.5 + 0.6 * fbm(vec3(xz / 5200.0, 12.5), 3, seed + 71u) * 1.6, 0.0, 1.0);
}

// swamps: very humid, not cold, low; flat hummocky relief with standing water at base + SWAMP_WATER_OFFSET
const float SWAMP_WATER_OFFSET = 0.15;
float swampWeight(vec2 xz, float base, uint seed) {
    if (base > 20.0 || base < -1.0) return 0.0;
    float t = climateTemperatureSea(xz, seed) - 0.0065 * max(base, 0.0);
    return smoothstep(0.80, 0.88, climateHumidity(xz, seed)) * smoothstep(7.0, 11.0, t) *
           (1.0 - smoothstep(14.0, 20.0, base)) * smoothstep(-0.5, 1.0, base);
}

// Ridged multifractal (Musgrave): sharp crests, each octave weighted by the previous one. ~0 .. 1.
float ridgedNoise(vec2 p, int octaves, uint seed) {
    float sum = 0.0, amplitude = 0.5, frequency = 1.0, weight = 1.0;
    for (int i = 0; i < octaves; ++i) {
        float n = 1.0 - abs(gradientNoise(vec3(p * frequency, 13.5 + float(i)), seed + uint(i)) * 1.4);
        n = max(n, 0.0);
        n *= n * weight;
        weight = clamp(n * 1.8, 0.0, 1.0);
        sum += n * amplitude;
        frequency *= 2.03;
        amplitude *= 0.5;
    }
    return sum;
}

// Mountain ranges (30 km mask) with ridged crests (12 km): peaks ~4.5 km, cores of the highest ranges ~8.5 km.
// Gully noise (src/terrain/Density.hpp gully_noise): stripes along dir, one offset set per jittered cell. ~[-1, 1].
float gullyNoise(vec2 p, vec2 dir, float wavelength, uint seed) {
    vec2 q = p / wavelength;
    vec2 fl = floor(q);
    ivec2 c = ivec2(fl);
    vec2 f = q - fl;
    vec2 perp = vec2(-dir.y, dir.x);
    float sum = 0.0, wsum = 0.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            uint h = hashLattice(ivec3(c.x + i, 9, c.y + j), seed);
            vec2 point = vec2(float(i), float(j)) + vec2(float(h & 0xFFFFu), float(h >> 16)) / 65536.0;
            vec2 d = f - point;
            float w = exp(-dot(d, d) * 2.0);
            sum += cos(dot(d, perp) * 6.2831853 * 2.0) * w;
            wsum += w;
        }
    }
    return sum / max(wsum, 1e-6);
}

float mountainRange(vec2 xz, float inland, uint seed, out float rugged) {
    float r = fbm(vec3(xz / 30000.0, 14.5), 3, seed + 80u) * 1.6;
    float range = smoothstep(0.05, 0.45, r) * inland;
    if (range <= 0.0) {
        rugged = 0.0;
        return 0.0;
    }
    float crest = clamp((ridgedNoise(xz / 12000.0, 5, seed + 81u) - 0.2) / 0.6, 0.0, 1.0);
    float core = smoothstep(0.55, 0.85, r);
    rugged = range * crest;
    float scale = range * (4500.0 + 4000.0 * core);
    float height = pow(crest, 1.5) * scale;
    // erosion: gullies down the flanks (slope from the coarse crest field), none on the crests and valley floors
    if (height > 30.0) {
        const float E = 120.0;
        float c0 = ridgedNoise(xz / 12000.0, 2, seed + 81u);
        float cx = ridgedNoise((xz + vec2(E, 0.0)) / 12000.0, 2, seed + 81u);
        float cz = ridgedNoise((xz + vec2(0.0, E)) / 12000.0, 2, seed + 81u);
        vec2 g = vec2(cx - c0, cz - c0) / E * scale * 1.6;
        float slope = length(g);
        vec2 along = g / max(slope, 1e-6);
        float gully = 0.65 * gullyNoise(xz, along, 700.0, seed + 82u) + 0.35 * gullyNoise(xz, along, 260.0, seed + 83u);
        float flank = smoothstep(0.15, 0.7, slope) * smoothstep(0.05, 0.3, crest) * (1.0 - smoothstep(0.85, 1.0, crest));
        height += (gully - 0.35) * flank * (60.0 + 0.04 * height);
    }
    return max(height, 0.0);
}

// low-frequency continental level (no hills or mountains): the plain the rivers run on
float continentLevel(vec2 xz, uint seed) {
    float c = fbm(vec3(xz / 900.0, 0.5), 4, seed + 1u) * 1.6;
    return mix(-35.0, 6.0, smoothstep(-0.35, -0.05, c)) + smoothstep(-0.05, 0.6, c) * 28.0;
}

// land surface before rivers and lakes; level: the low-frequency continental part (no hills or mountains)
float rawLand(vec2 xz, uint seed, out float mountain, out float level) {
    float c = fbm(vec3(xz / 900.0, 0.5), 4, seed + 1u) * 1.6;
    float e = fbm(vec3(xz / 600.0, 1.5), 3, seed + 2u) * 1.6;
    float w = fbm(vec3(xz / 300.0, 2.5), 3, seed + 3u) * 1.6;
    float ridged = 1.0 - abs(w);
    float h = mix(-35.0, 6.0, smoothstep(-0.35, -0.05, c)) + smoothstep(-0.05, 0.6, c) * 28.0;
    level = h;
    mountain = smoothstep(-0.1, 0.45, c) * (1.0 - smoothstep(-0.3, 0.5, e)) * ridged * ridged;
    float rugged;
    float ocean = fbm(vec3(xz / 50000.0, 6.5), 3, seed + 40u) * 1.6; // large-scale inland mask
    h += mountain * 95.0 + mountainRange(xz, smoothstep(-0.05, 0.3, ocean), seed, rugged);
    mountain = max(mountain, rugged);

    // dolines: bowl (1 - r^2)^2, zero slope at the rim
    Doline dl;
    if (dolineAt(xz, seed, dl)) {
        vec2 o = dolineOffset(xz, dl.centre, seed);
        float r2 = dot(o, o) / (dl.radius * dl.radius);
        if (r2 < 1.0) {
            h -= dl.depth * (1.0 - r2) * (1.0 - r2) * karstMask(xz, h, seed);
        }
    }
    return h;
}

// ---------------- rivers and lakes (src/terrain/Density.hpp: carve_water) ----------------
// Rivers: the zero set of a domain-warped 3.6 km noise is the channel centre line (|n| * 2200 ~ distance in m).
// The surface W sits on the continental level (a smooth plain-scale field, down to the sea at the coast) and never
// above the local land - 0.8 m; the land is carved into a parabolic bed under W and a valley whose walls rise
// ~1:2.5 back to the land. Where the valley would be deeper than RIVER_MAX_RELIEF (mountains) the river has not
// started yet (its source), and dry climates have none. Lakes: one possible lake per 1.8 km cell, a flat level just
// below the land at its centre, a bowl inside the (noise-warped) shore and a ring lifted above the level around it,
// so the water is always contained. Ice: inland water and the sea freeze in the shader (water.frag), not here.
const float RIVER_MAX_RELIEF = 160.0;
const float LAKE_CELL = 1800.0;
const uint WATER_NONE = 0u;
const uint WATER_RIVER = 2u;
const uint WATER_LAKE = 3u;

struct InlandWater {
    float level;  // water surface height
    float weight; // > 0: draw the water surface here (the carved ground hides it where it is above the level)
    uint kind;
};

float riverDistance(vec2 xz, uint seed) {
    vec2 warp = vec2(gradientNoise(vec3(xz / 1700.0, 22.5), seed + 91u), gradientNoise(vec3(xz / 1700.0, 23.5), seed + 92u));
    float n = gradientNoise(vec3((xz + warp * 900.0) / 3600.0, 21.5), seed + 90u);
    return abs(n) * 2200.0;
}

float carveWater(vec2 xz, float land, float level, uint seed, out InlandWater water) {
    water.level = -1e9;
    water.weight = 0.0;
    water.kind = WATER_NONE;
    float h = land;
    // river
    float hum = climateHumidity(xz, seed);
    float Wp = max(0.15, level * 0.85 - 0.7); // surface target here; refined at the centre line below
    float relief = land - Wp;
    float halfW = mix(4.0, 22.0, 1.0 - smoothstep(4.0, 60.0, Wp)) * smoothstep(0.12, 0.32, hum) *
                  (1.0 - smoothstep(RIVER_MAX_RELIEF * 0.55, RIVER_MAX_RELIEF, relief)) * smoothstep(-4.0, 1.0, land);
    if (halfW > 1.5) {
        float t = riverDistance(xz, seed);
        float valley = halfW * 1.6 + 2.5 * max(relief, 0.0) + 6.0;
        if (t < valley) {
            // the surface is flat across the channel: the level is taken at the nearest centre-line point
            const float E = 4.0;
            vec2 g = vec2(riverDistance(xz + vec2(E, 0.0), seed) - riverDistance(xz - vec2(E, 0.0), seed),
                          riverDistance(xz + vec2(0.0, E), seed) - riverDistance(xz - vec2(0.0, E), seed)) / (2.0 * E);
            vec2 centre = xz - g / max(dot(g, g), 1e-4) * t; // t / |g| along -g / |g|
            float W = max(0.15, continentLevel(centre, seed) * 0.85 - 0.7);
            float depth = 0.8 + halfW * 0.08;
            // bed: parabola under the level; banks: graded from W + 0.4 at the edge back to the land at the valley
            // rim (lowers hills, lifts low ground into a levee: the water stays inside)
            if (t < halfW) {
                h = min(h, W + 0.4 - (depth + 0.4) * (1.0 - (t / halfW) * (t / halfW)));
            } else {
                h = W + 0.4 + (land - W - 0.4) * smoothstep(halfW, valley, t);
            }
            water.level = W;
            water.weight = (1.0 - smoothstep(halfW, valley, t)) * smoothstep(0.0, 1.5, land);
            water.kind = WATER_RIVER;
        }
    }
    // lake
    ivec2 cell = ivec2(floor(xz / LAKE_CELL));
    uint hc = hashLattice(ivec3(cell.x, 9, cell.y), seed + 95u);
    if ((hc & 255u) < 128u) { // half of the cells
        vec2 centre = (vec2(cell) + 0.32 + 0.36 * vec2(float((hc >> 8) & 255u), float((hc >> 16) & 255u)) / 255.0) * LAKE_CELL;
        float radius = 120.0 + 240.0 * float((hc >> 24) & 15u) / 15.0;
        vec2 o = xz - centre;
        float r = length(o) / radius;
        if (r < 1.7) {
            float shore = 1.0 + 0.22 * gradientNoise(vec3(xz / 160.0, 25.5), seed + 96u) +
                          0.1 * gradientNoise(vec3(xz / 45.0, 26.5), seed + 97u);
            r /= shore;
            // level: below the land at the centre and at 4 rim points (r = 1.2), so the shore holds the water; a
            // cell whose rim falls far below its centre (hilltop, coast) has no lake
            float cm, cl, rm;
            float centreLand = rawLand(centre, seed, cm, cl);
            float rim = min(min(rawLand(centre + vec2(radius * 1.2, 0.0), seed, rm, cl),
                                rawLand(centre - vec2(radius * 1.2, 0.0), seed, rm, cl)),
                            min(rawLand(centre + vec2(0.0, radius * 1.2), seed, rm, cl),
                                rawLand(centre - vec2(0.0, radius * 1.2), seed, rm, cl)));
            float L = min(centreLand - 1.5, rim - 1.0);
            if (L > 2.0 && L < 2600.0 && cm < 0.55 && centreLand - L < 25.0 && r < 1.6) {
                float depth = 2.0 + radius * 0.035;
                if (r < 1.0) {
                    h = min(h, L - depth * (1.0 - r * r) + 0.3 * smoothstep(0.8, 1.0, r));
                }
                // shore ring: hills are graded down to a 5 % beach that blends back into the land by r = 1.45, and
                // low ground is lifted above the level (a dam) out to r = 1.3, fading by 1.6: the water stays contained
                if (r >= 1.0) {
                    float beach = L + 0.3 + (r - 1.0) * radius * 0.05;
                    float upper = mix(L + 0.3, h, smoothstep(1.0, 1.45, r));
                    float lower = min(beach, h + 3.0) - smoothstep(1.3, 1.6, r) * 1000.0; // lift at most 3 m
                    h = max(min(h, upper), lower);
                }
                water.level = L;
                water.weight = 1.0 - smoothstep(1.0, 1.3, r);
                water.kind = WATER_LAKE;
            }
        }
    }
    return h;
}

float baseHeightWater(vec2 xz, uint seed, out float mountain, out InlandWater water) {
    float level;
    float h = rawLand(xz, seed, mountain, level);
    h = carveWater(xz, h, level, seed, water);

    // ocean basins (50 km scale): continental slope down to a 4.5-6 km abyssal plain, trenches to MAX_OCEAN_DEPTH
    float o = fbm(vec3(xz / 50000.0, 6.5), 3, seed + 40u) * 1.6;
    float basin = smoothstep(-0.1, 0.35, -o);
    float abyss = 4500.0 + 1500.0 * fbm(vec3(xz / 7000.0, 7.5), 2, seed + 41u);
    float trench = smoothstep(0.75, 1.0, 1.0 - abs(gradientNoise(vec3(xz / 30000.0, 8.5), seed + 42u)));
    trench *= trench;
    float seabed = -abyss - (MAX_OCEAN_DEPTH - abyss) * trench * smoothstep(0.6, 1.0, basin);
    mountain *= 1.0 - basin;
    if (basin > 0.0) water.weight *= 1.0 - smoothstep(0.0, 0.05, basin);
    return mix(h, seabed, basin);
}

float baseHeight(vec2 xz, uint seed, out float mountain) {
    InlandWater water;
    return baseHeightWater(xz, seed, mountain, water);
}

// caveWeight: 1 = full caves, 0 = none. Only LOD 0 (2 m voxels, within ~256 m of the camera) keeps caves:
// coarser voxels alias the 26-38 m caves into noise blobs and spend most of the triangle budget on them.
float caveWeightForVoxel(float voxel) {
    return 1.0 - smoothstep(2.0, 4.0, voxel);
}

// World floor (design: 15 km down, mirrored by Constants in TerrainLayout.hpp). A cavern spans the last few hundred
// metres: its ceiling hangs from MANTLE_CEILING, the lava sea (rendered as a plane) covers its floor.
const float MANTLE_LAVA_LEVEL = -15000.0;
const float MANTLE_FLOOR = -15060.0;
const float MANTLE_CEILING = -14700.0;

float mantleCeiling(vec2 xz, uint seed) {
    float broad = fbm(vec3(xz / 1800.0, 3.5), 3, seed + 30u) * 110.0;
    float ridge = 1.0 - abs(gradientNoise(vec3(xz / 140.0, 4.5), seed + 31u));
    ridge *= ridge;
    ridge *= ridge * ridge; // ^6: hanging ridges and near-pillars
    return MANTLE_CEILING + broad - ridge * 170.0;
}

// cenote pit under a doline: irregular walls, ledges, closing at its bottom; < 0 inside
float pitDensity(vec3 p, float h, uint seed) {
    Doline dl;
    if (!dolineAt(p.xz, seed, dl) || dl.pitDepth <= 0.0) {
        return 1000.0;
    }
    float mask = karstMask(p.xz, h + dl.depth, seed); // ~ height before the bowl (mask edges are soft anyway)
    float z = h - p.y;
    vec2 q = dolineOffset(p.xz, dl.centre, seed) +
             vec2(gradientNoise(p / 10.0, seed + 54u), gradientNoise(p / 10.0 + vec3(5.2, 1.3, 7.7), seed + 54u)) * 4.0;
    float ledges = smoothstep(0.6, 1.0, fract(z / 22.0)) * 0.25;
    float radius = dl.radius * 0.35 * (0.8 + ledges + 0.15 * gradientNoise(vec3(p.xz / 9.0, p.y / 14.0), seed + 53u));
    radius *= mask * (1.0 - smoothstep(dl.pitDepth * 0.7, dl.pitDepth, z));
    return (length(q) - radius) * 0.45;
}

// fault fissures: tilted (60-90 degree dip) sheet-like slots, 3-8 m wide, coherent over ~1 km of depth
float fissureDensity(vec3 p, uint seed) {
    float zone = smoothstep(0.1, 0.35, gradientNoise(p / 1500.0, seed + 60u));
    if (zone <= 0.0) {
        return 1000.0;
    }
    vec2 tilt = vec2(gradientNoise(vec3(p.xz / 4000.0, 12.5), seed + 61u),
                     gradientNoise(vec3(p.xz / 4000.0, 13.5), seed + 61u)) * 0.9;
    vec3 q = vec3(p.x + p.y * tilt.x, p.y, p.z + p.y * tilt.y);
    float n = gradientNoise(vec3(q.x / 260.0, q.y / 1100.0, q.z / 260.0), seed + 62u);
    float width = (0.006 + 0.010 * (gradientNoise(p / 90.0, seed + 63u) * 0.5 + 0.5)) * zone;
    float open = smoothstep(-0.2, 0.15, gradientNoise(vec3(q.x / 150.0, q.y / 220.0, q.z / 150.0), seed + 64u));
    return (abs(n) - width * open) * 260.0 * 0.45;
}

// lava tubes below ~8 km: flattened, gently inclined tunnels (spaghetti in a vertically squashed domain)
float lavaTubeDensity(vec3 p, uint seed) {
    // ~20% of the deep rock holds tube systems
    float g = smoothstep(7500.0, 9000.0, -p.y) * smoothstep(0.2, 0.35, gradientNoise(p / 900.0, seed + 72u));
    if (g <= 0.0) {
        return 1000.0;
    }
    vec3 q = vec3(p.x / 220.0, p.y / 70.0, p.z / 220.0);
    float n1 = gradientNoise(q, seed + 70u);
    float n2 = gradientNoise(q + vec3(31.7, -5.3, 11.1), seed + 71u);
    return (abs(n1) + abs(n2) - 0.045 * g) * 70.0 * 0.45;
}

float terrainDensity(vec3 p, uint seed, float caveWeight) {
    float mountain;
    InlandWater water;
    float h = baseHeightWater(p.xz, seed, mountain, water);
    float swamp = swampWeight(p.xz, h, seed);
    // flatter in swamps and on river / lake beds and shores (the water level must meet the ground cleanly)
    float d = (h - p.y) * 0.12 + fbm(p / 35.0, 3, seed + 4u) * (1.2 + mountain * 2.5) * mix(1.0, 0.14, swamp) *
                                     mix(1.0, 0.3, water.weight);
    if (swamp > 0.0) d += swamp * gradientNoise(p / 6.0, seed + 5u) * 0.07; // hummocks ~0.6 m

    float depth = h - p.y;
    // mantle cavern at every LOD (unlike the caves): open between the floor and the ceiling
    d = min(d, max(p.y - min(mantleCeiling(p.xz, seed), h - 250.0), MANTLE_FLOOR - p.y) * 0.12);

    // noise caves (cheese + spaghetti + cenote pits + fault fissures + lava tubes), all local pure functions; caverns widen with depth
    float cheese = (0.36 + 0.12 * smoothstep(500.0, 9000.0, depth) - gradientNoise(p / 38.0, seed + 10u)) * 5.0;
    float s1 = gradientNoise(p / 26.0, seed + 11u);
    float s2 = gradientNoise(p / 26.0 + vec3(17.3, 5.1, -9.7), seed + 12u);
    float spaghetti = (abs(s1) + abs(s2) - 0.075) * 12.0;
    // cave regions: about 60% of the rock has no noise caves (keeps the LOD-0 triangle budget underground)
    float region = smoothstep(-0.1, 0.2, gradientNoise(p / 420.0, seed + 13u));
    float cave = min(min(cheese, spaghetti) + (1.0 - region) * 6.0, min(fissureDensity(p, seed), lavaTubeDensity(p, seed)));
    // under the sea the first ~100 m stay sealed (smoothstep needs edge0 < edge1, else undefined)
    cave += (1.0 - smoothstep(-2.0, 6.0, h)) * 8.0 * (1.0 - smoothstep(60.0, 120.0, depth));
    // seal the first meters below the surface; only strong cave values (cenotes, big caverns) break through
    cave += max(0.0, 9.0 - depth) * 0.45;
    // nothing hollow under the lava sea (the chunks below the mantle floor are never generated)
    cave += max(0.0, MANTLE_LAVA_LEVEL - p.y) * 0.5;
    // cenote pits are collapses: they open to the surface (karst only exists on land, so no sea seal either)
    cave = min(cave, pitDensity(p, h, seed));
    if (caveWeight <= 0.0) {
        return d;
    }
    return min(d, mix(d + 1.0, cave, caveWeight));
}

#endif
