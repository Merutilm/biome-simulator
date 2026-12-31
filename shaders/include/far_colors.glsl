//
// Created by Claude Opus 5.6 on 2026-12-30.
//
// Colours of the land beyond the chunks from the surface cache alone: the ground of far_terrain.frag, and the mountains that
// water mirrors (water.frag, far_terrain.frag). Includers include climate.glsl, surface_colors.glsl and clouds.glsl before.

#ifndef FAR_COLORS_GLSL
#define FAR_COLORS_GLSL

/** Slope of the ground (dh/dx, dh/dz) over two texels of a level. */
vec2 groundSlope(vec2 xz, int level) {
    float size = float(1 << level);
    return vec2(surfaceHeight(xz + vec2(size, 0.0), level) - surfaceHeight(xz - vec2(size, 0.0), level),
                surfaceHeight(xz + vec2(0.0, size), level) - surfaceHeight(xz - vec2(0.0, size), level)) / (2.0 * size);
}

/** -1 .. 1, patches of the ground, as wide as they are still seen. pixel: m, a pixel there */
float farPatches(vec2 xz, float pixel) {
    float octave = max(log2(6.0 * pixel / 35.0), 0.0), wide = 35.0 * exp2(floor(octave));
    return mix(gradientNoise(vec3(xz / wide, 3.7), 187u), gradientNoise(vec3(xz / (2.0 * wide), 3.7), 187u), fract(octave));
}

/** Ground, rock, snow and forest. slope: 1 - the height of the normal, distance: m to the camera, heat: SurfaceSample.heat */
vec3 farAlbedo(vec3 p, float slope, BiomeSample bs, float patches, float pixel, float distance, float heat) {
    float melted = meltedShare(p, heat, pixel);
    bs = meltedGround(bs, melted);
    GroundNoise even = GroundNoise(0.5, smoothstep(-0.3, 0.6, patches), 1.0);
    vec3 albedo = mix(biomeGround(bs.primary, even, 1e6), biomeGround(bs.secondary, even, 1e6), bs.blend) * (1.0 + 0.22 * patches);
    float fall = rimeFall(normalize(scene.sunDir.xyz)) * (1.0 - stormWetness(scene));
    if (fall > 0.0) albedo = rimed(albedo, bs, mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend), fall, rimeClouds(stormLevel(scene)));

    float rock = smoothstep(0.35, 0.55, slope);
    rock = max(rock, (bs.primary == BIOME_ALPINE ? 0.35 : 0.0) * smoothstep(0.1, 0.3, slope));
    if (rock > 0.0) albedo = mix(albedo, rockColor(p, slope, bs, pixel) * (1.0 + 0.3 * patches), rock);
    vec2 snow = snowOnGround(p, slope, bs, pixel, melted);
    const vec3 SNOW = vec3(0.86, 0.89, 0.94);
    albedo = mix(albedo, mix(SNOW, vec3(0.42, 0.62, 0.74), 0.75 * snow.y), snow.x * (1.0 - 0.5 * rock));

    // forests: up to 5.4 km the crowns of far_trees.vert stand on it, between them one looks into the shade (as in
    // terrain_shading.glsl), behind them this is all that is seen of them
    float cover = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) * smoothstep(3.0, 6.0, p.y) * (1.0 - smoothstep(0.35, 0.6, slope));
    float alone = smoothstep(4300.0, 5400.0, distance);
    vec3 canopy = mix(canopyColor(bs.primary), canopyColor(bs.secondary), bs.blend) * (mix(1.0, 0.6, alone) + 0.2 * patches);
    return mix(albedo, canopy, min(mix(1.0, 1.3, alone) * cover, 1.0)) * mix(1.0, mix(0.4, 1.0, alone), min(1.5 * cover, 1.0));
}

/** m from the ground up to the ray that rises by rise per m from p along, x m away (horizontal). */
float heightAbove(vec3 p, vec2 along, float rise, float x) {
    vec2 xz = p.xz + along * x;
    return p.y + rise * x + earthDrop(x) - surfaceHeight(xz, surfaceLevel(xz));
}

/** Whether the ray from p (world) along dir meets the land behind the chunks. from: m, where to begin, way: m to the land */
bool landAlong(vec3 p, vec3 dir, float from, out float way) {
    const int STEPS = 12, FINER = 2;
    const float HIGHEST = 16000.0, GROWTH = 1.42;
    way = 0.0;
    float across = length(dir.xz), rise = dir.y / max(across, 1e-3);
    if (rise > 1.0) return false;
    vec2 along = dir.xz / across;
    float x = max(from * across, 300.0), last = 0.0, before = 1.0, above = 1.0;
    [[dont_unroll]] for (int i = 0; i < STEPS && above >= 0.0 && p.y + rise * x < HIGHEST; ++i) {
        above = heightAbove(p, along, rise, x);
        if (above >= 0.0) {
            last = x;
            before = above;
            x *= GROWTH;
        }
    }
    if (above >= 0.0) return false;
    [[dont_unroll]] for (int i = 0; i < FINER; ++i) {
        float middle = 0.5 * (last + x), here = heightAbove(p, along, rise, middle);
        if (here < 0.0) {
            x = middle;
            above = here;
        } else {
            last = middle;
            before = here;
        }
    }
    way = mix(last, x, before / (before - above)) / across;
    return true;
}

/** The far land that water at p (world) mirrors along r, in the haze of the whole way. seen: m from the camera to p */
bool mirroredLand(vec3 p, vec3 r, float seen, inout vec3 color) {
    float way;
    if (!landAlong(p, r, detailExit(p, r, scene), way)) return false;
    vec2 xz = p.xz + r.xz * way;
    int level = surfaceLevel(xz);
    SurfaceSample column = surfaceAt(xz, level);
    vec3 at = vec3(xz.x, column.height, xz.y);
    vec2 gradient = groundSlope(xz, level);
    vec3 n = normalize(vec3(-gradient.x, 1.0, -gradient.y)), lightDir = KEY_DIR;
    float pixel = max((seen + way) * PIXEL, 0.2 * float(1 << level));
    BiomeSample bs = biomeSample(at.y, n.y, column.temperature, column.humidity, column.zone, column.water);
    float lit = KEY_ON ? max(dot(n, lightDir), 0.0) : 0.0;
    if (lit > 0.0) lit *= cloudShadow(at, lightDir);

    // no crowns stand in the mirror: the forest itself
    color = farAlbedo(at, 1.0 - n.y, bs, farPatches(xz, pixel), pixel, 1e6, column.heat) * (KEY_COLOR * lit + skyAmbient(SKY_LIGHT, at.y) * (0.61 + 0.39 * n.y));
    color = sceneFog(color, r * (seen + way), scene);
    return true;
}

#endif
