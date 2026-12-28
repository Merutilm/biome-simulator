#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.6 on 2026-12-28.
//
// The land beyond the chunks: the ground, rock, snow and forest colours of terrain_shading.glsl without their textures, lit by
// the sun (shadows of the mountains from the heights themselves) and the sky.

#include "scene_common.glsl"
#include "density.glsl"
#include "climate.glsl"
#include "surface_colors.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
#include "cave.glsl"
#define SURFACE_BINDING 0
#include "clouds.glsl"
#include "far_terrain.glsl"

layout (location = 0) in vec3 inRelPos;
layout (location = 1) flat in int inLevel;
layout (location = 0) out vec4 outColor;

/** Slope of the ground (dh/dx, dh/dz) over two texels of a level. */
vec2 groundSlope(vec2 xz, int level) {
    float size = float(1 << level);
    return vec2(surfaceHeight(xz + vec2(size, 0.0), level) - surfaceHeight(xz - vec2(size, 0.0), level),
                surfaceHeight(xz + vec2(0.0, size), level) - surfaceHeight(xz - vec2(0.0, size), level)) / (2.0 * size);
}

/** Share of the light that no mountain toward the sun takes away. p: world, size: m, texel of the level there. */
float mountainShadow(vec3 p, vec3 lightDir, float size) {
    const int STEPS = 11;
    float across = max(length(lightDir.xz), 1e-3), rise = lightDir.y / across;
    vec2 along = lightDir.xz / across;
    float lit = 1.0, way = 1.6 * size;
    for (int i = 0; i < STEPS && lit > 0.0; ++i) {
        vec2 xz = p.xz + along * way;
        float above = p.y + rise * way - surfaceHeight(xz, surfaceLevel(xz));

        // the edge of the shadow widens with the way
        lit = min(lit, 0.5 + above / (0.03 * way + 0.3 * size));
        way *= 1.55;
    }
    return clamp(lit, 0.0, 1.0);
}

/** Sea, lakes and rivers seen from far away: like water.frag, whose waves have become a wider image of the sun. */
vec3 waterFar(vec3 p, float depth, bool sea, vec3 v, float lit) {
    SkyLight sky = SKY_LIGHT;
    float fresnel = 0.02 + 0.98 * pow(1.0 - max(v.y, 0.0), 5.0);
    vec3 deep = mix(sea ? vec3(0.075, 0.085, 0.060) : vec3(0.06, 0.07, 0.05), sea ? vec3(0.02, 0.09, 0.13) : vec3(0.018, 0.055, 0.060),
                    smoothstep(0.0, 7.0, depth)) * skyLevel(sky);
    vec3 h = normalize(v + KEY_DIR);
    float glint = pow(max(h.y, 0.0), 90.0) * 6.5 * fresnel * lit * (1.0 - sky.overcast);
    vec3 r = normalize(vec3(-v.x, max(v.y, 0.0) + 1e-3, -v.z));
    return mix(deep, skyColorNoDiscAt(r, sky, 0.0), fresnel) + KEY_COLOR * glint;
}

void main() {
    vec3 cam = cameraWorld(scene);
    vec2 xz = inRelPos.xz + cam.xz;
    float distance = length(inRelPos), pixel = distance * PIXEL;
    float size = float(1 << inLevel), morph = farMorph(xz, inLevel);
    float ground = surfaceHeight(xz, inLevel);
    vec2 gradient = groundSlope(xz, inLevel);
    if (morph > 0.0) {
        ground = mix(ground, surfaceHeight(xz, inLevel + 1), morph);
        gradient = mix(gradient, groundSlope(xz, inLevel + 1), morph);
    }

    // the biomes are numbers, which no filter can mix: every pixel and frame takes another texel nearby
    float frame = mod(floor(scene.cameraFrac.w * 60.0), 64.0);
    vec2 dice = fract(52.9829189 * fract(vec2(dot(gl_FragCoord.xy + 5.588238 * frame, vec2(0.06711056, 0.00583715)),
                                              dot(gl_FragCoord.yx + 3.71 * frame, vec2(0.06711056, 0.00583715)))));
    SurfaceSample column = surfaceAt(xz + (dice - 0.5) * size, inLevel);
    float cover = textureLod(surfaceClimate, vec3(surfaceUV(xz, inLevel), float(inLevel)), 0.0).w;
    column.water.weight = max(cover, 0.0);
    column.lava = max(-cover, 0.0);
    column.cooled = lavaCooling(surfaceUV(xz, inLevel), inLevel, column.lava, surfaceHeight(xz, inLevel));

    vec3 v = -inRelPos / distance;
    vec3 lightDir = KEY_DIR;
    float waterLevel = farWater(xz, ground, inLevel);
    float airT = column.temperature - 0.0065 * max(ground, 0.0);
    bool water = waterLevel > ground;
    vec3 p = vec3(xz.x, water ? waterLevel : ground, xz.y);
    bool sea = water && waterLevel <= SEA_LEVEL;

    // the same floes as in water.frag
    bool frozen = water && airT < (sea ? -7.0 : -2.0) &&
                  (!sea || smoothstep(0.05, 0.25, gradientNoise(vec3(xz * 0.004, 6.1), 86u) + 0.12 * (-7.0 - airT)) > 0.5);

    // wide texels cut the steepest places off
    vec2 steep = water ? vec2(0.0) : gradient * (1.0 + 0.09 * float(max(inLevel - 3, 0)));
    vec3 n = normalize(vec3(-steep.x, 1.0, -steep.y));
    float slope = 1.0 - n.y;

    float lit = 0.0;
    if (dot(n, lightDir) > 0.0 && KEY_ON) lit = mountainShadow(p, lightDir, size) * cloudShadow(p, lightDir);
    if (water && !frozen) {
        outColor = vec4(sceneFog(waterFar(p, waterLevel - ground, sea, v, lit), inRelPos, scene), 1.0);
        return;
    }

    vec3 albedo;
    if (frozen) {
        albedo = vec3(0.82, 0.87, 0.91);
    } else {
        BiomeSample bs = biomeSample(p.y, n.y, column.temperature, column.humidity, column.zone, column.water);

        // patches of the size that is still seen
        float octave = max(log2(6.0 * pixel / 35.0), 0.0), wide = 35.0 * exp2(floor(octave));
        float patches = mix(gradientNoise(vec3(xz / wide, 3.7), 187u), gradientNoise(vec3(xz / (2.0 * wide), 3.7), 187u), fract(octave));
        GroundNoise even = GroundNoise(0.5, smoothstep(-0.3, 0.6, patches), 1.0);
        albedo = mix(biomeGround(bs.primary, even, 1e6), biomeGround(bs.secondary, even, 1e6), bs.blend) * (1.0 + 0.22 * patches);

        float rock = smoothstep(0.35, 0.55, slope);
        rock = max(rock, (bs.primary == BIOME_ALPINE ? 0.35 : 0.0) * smoothstep(0.1, 0.3, slope));
        if (rock > 0.0) albedo = mix(albedo, rockColor(p, slope, bs, pixel) * (1.0 + 0.3 * patches), rock);
        vec2 snow = snowOnGround(p, slope, bs, pixel);
        const vec3 SNOW = vec3(0.86, 0.89, 0.94);
        albedo = mix(albedo, mix(SNOW, vec3(0.42, 0.62, 0.74), 0.75 * snow.y), snow.x * (1.0 - 0.5 * rock));

        // forests: up to 5.4 km the crowns of far_trees.vert stand on it, between them one looks into the shade
        float cover = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend) * smoothstep(3.0, 6.0, p.y) * (1.0 - smoothstep(0.35, 0.6, slope));
        vec3 canopy = mix(canopyColor(bs.primary), canopyColor(bs.secondary), bs.blend) * (0.6 + 0.2 * patches);
        albedo = mix(albedo, canopy, min(1.3 * cover, 1.0)) * mix(1.0, 0.4, min(1.5 * cover, 1.0) * (1.0 - smoothstep(4300.0, 5400.0, distance)));
    }

    // gullies and ribs that the texels are too wide for, more of them where it is steep
    float relief = min(1.8 * slope, 0.6) * (frozen ? 0.0 : 1.0);
    vec3 q = vec3(mat2(0.8, 0.6, -0.6, 0.8) * xz / (2.6 * size), 0.004 * p.y);
    n = normalize(n - relief * vec3(1.0, 0.0, 1.0) * (gradientNoiseSlope(q, 191u) + 0.6 * gradientNoiseSlope(2.3 * q.yxz, 192u)).xzy * vec3(1.0, 0.0, 1.0));

    vec3 ambient = skyAmbient(SKY_LIGHT, p.y) * (0.61 + 0.39 * n.y) * (1.0 - 0.25 * smoothstep(0.1, 0.5, slope));

    // light from the lit ground around
    ambient += KEY_COLOR * max(lightDir.y, 0.0) * 0.06 * (1.0 - 0.5 * n.y);
    float molten = smoothstep(0.35, 0.65, column.lava);
    albedo = mix(albedo, vec3(0.022, 0.020, 0.020), molten);
    vec3 color = albedo * (KEY_COLOR * max(dot(n, lightDir), 0.0) * lit + ambient);
    if (molten > 0.0) color += molten * openLavaGlow(p, n, column.cooled, scene.cameraFrac.w, distance);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
