#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
#extension GL_EXT_ray_query : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
//
// Vegetation shading: two-sided leaves (normal flipped toward the viewer) with back-lit translucency, bark, glowing
// mushroom spots. Sun shadows from the same TLAS as the terrain (trees shadow the ground, each other and themselves).

#include "scene_common.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (set = 0, binding = 2) uniform accelerationStructureEXT tlas;
#define MAT_BINDING 5
#define GI_BINDING 7
#define SURFACE_BINDING 8

#include "terrain_shading.glsl"
#include "vegetation_common.glsl"
#include "flowers.glsl"
#include "ground_pieces.glsl"
#include "wind.glsl"
#include "plant_snow.glsl"
#include "trunk_water.glsl"
#ifndef GRASS_PASS
// not in the grass: it has the shade of each tuft from its vertices. After terrain_shading.glsl, which would shade the ground with it
#define SHADE_BINDING 11
#include "mammal_shades.glsl"
#endif

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec3 inAlbedo;
layout (location = 3) flat in uint inMaterial;
layout (location = 4) in float inHeight;
layout (location = 5) in vec2 inUv;
layout (location = 6) flat in uint inKind;
layout (location = 7) in vec3 inRestPos;
layout (location = 8) in vec2 inFlow;
layout (location = 0) out vec4 outColor;
layout (location = 1) out vec2 outFlow; // MF_FLOW

// grass.frag is this file with GRASS_PASS (compile.sh): the driver drops what the other one needs
#ifdef GRASS_PASS
const bool grass = true;
#else
const bool grass = false;
#endif

layout (early_fragment_tests) in; // the depth pass (leaf_depth.frag) already cut the leaf shapes out

const uint MATERIAL_BARK = 0u;
const uint MATERIAL_LEAF = 1u;
const uint MATERIAL_GLOW = 2u;
const uint MATERIAL_FLESH = 3u; // mushroom: smooth fibrous flesh, glow keyed from the interpolated colour

// tangent-space normal onto the surface, frame from screen derivatives (cotangent frame, Schueler 2013)
vec3 perturbNormal(vec3 n, vec3 p, vec2 uv, vec3 tn) {
    vec3 dp1 = dFdx(p), dp2 = dFdy(p);
    vec2 duv1 = dFdx(uv), duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, n), dp1perp = cross(n, dp1);
    vec3 t = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 b = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = inversesqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
    return normalize(t * invmax * tn.x + b * invmax * tn.y + n * tn.z);
}

/**
 * How much of a birch at world point p is black, cracked bark (0 .. 1): scars wider than high, more of them toward the
 * foot of the trunk. By the place in the world, so that no two trunks are alike. height: above the root (m).
 */
float birchScar(vec3 p, float height) {
    float pixel = max(length(dFdx(inRelPos)), length(dFdy(inRelPos)));
    float foot = 1.0 - smoothstep(0.2, 1.8, height);
    float share = 0.06 + 0.45 * foot;
    float resolved = 1.0 - smoothstep(0.05, 0.14, pixel);
    if (resolved <= 0.0) return share;
    float scar = gradientNoise(p * vec3(3.1, 8.0, 3.1), 211u) + 0.35 * gradientNoise(p * vec3(9.0, 26.0, 9.0), 212u);
    float ragged = 0.10 * gradientNoise(p * vec3(35.0, 90.0, 35.0), 213u) * (1.0 - smoothstep(0.004, 0.012, pixel));
    float edge = mix(0.40, 0.02, foot);
    return mix(share, smoothstep(edge, edge + 0.05 + 2.0 * pixel, scar + ragged), resolved);
}

// up to here (m) the moss on bark is a layer with a relief, beyond a colour
const float MOSS_LAYER_REACH = 40.0;
const vec3 MOSS_COLOR = vec3(0.075, 0.115, 0.035);

/**
 * How much of the bark lies under moss (0 .. 1): in the shade of the north side, on the foot and on top of what leans.
 * amount: of this tree, height: above the root (m), torn: noise for the edge, -1 .. 1.
 */
float barkMoss(vec3 p, vec3 n, float height, float amount, float torn) {
    float north = -n.z / max(length(n.xz), 0.2);

    // where the trunk goes over into its roots the surfaces face every way: it grows there by place, without a seam at the joint
    float turned = mix(0.25, 1.0, smoothstep(0.05, 0.90, height)) * (0.30 * north + 0.35 * max(n.y, 0.0));
    float place = 0.38 + turned + 0.28 * exp(-max(height, 0.0) / 1.6) - 0.12 * smoothstep(2.0, 9.0, height) +
                  0.45 * gradientNoise(p * vec3(2.2, 1.1, 2.2), 220u) + 0.25 * torn;

    // narrow: in a wide one the bumps of the layer would stand as pillows
    return 0.92 * amount * smoothstep(0.48, 0.66, place);
}

/** m, the water around a stone or a weed: the sea or a river or a lake beside it. */
float waterAround(vec2 xz) {
    InlandWater water = surfaceAt(xz).water;
    bool inland = water.kind != WATER_NONE && water.kind != WATER_LAVA && (water.weight > 0.3 || watered(xz, water));
    return inland ? max(water.level, SEA_LEVEL) : SEA_LEVEL;
}

#ifndef GRASS_PASS
/**
 * The ground laid against a plant has the dew and the rime of the ground around it (shadeTerrainEx). share: how much of its colour follows,
 * white: rimeOnLeaves there.
 */
vec3 rimedSoil(vec3 color, vec3 pw, float share, out float white) {
    white = 0.0;
    float fall = rimeFall(normalize(scene.sunDir.xyz)) * (1.0 - stormWetness(scene));
    if (fall <= 0.0) return color;
    SurfaceSample s = surfaceAt(pw.xz);
    BiomeSample bs = biomeSample(pw.y, 1.0, s.temperature, s.humidity, s.zone, s.water);
    if (sandy(bs.primary)) return color;
    float cover = mix(TREE_COVER[bs.primary], TREE_COVER[bs.secondary], bs.blend);
    white = rimeOnLeaves(bs, cover, fall, rimeClouds(stormLevel(scene)));
    return mix(color, rimed(color, bs, cover, fall, rimeClouds(stormLevel(scene))), share);
}

vec3 rimedSoil(vec3 color, vec3 pw, float share) {
    float white;
    return rimedSoil(color, pw, share, white);
}
#endif

void main() {
    outFlow = inFlow;
    vec3 n = normalize(inNormal);
    vec3 geomN = n;
    bool leaf = inMaterial == MATERIAL_LEAF;
    bool rock = !grass && (inKind & 4u) != 0u;
    bool inCave = !grass && (inKind & 16u) != 0u; // stands or hangs in a cave: no sky light
    bool ice = !grass && (inKind & 64u) != 0u;
    bool crystal = !grass && (inKind & 128u) != 0u;
    bool dry = !grass && (inKind & 256u) != 0u;
    bool mound = !grass && (inKind & 1u << 30) != 0u;

    // a leaf by itself: inUv lies in the atlas
    bool single = !grass && (inKind & LEAF_SINGLE) != 0u;
    float underground = inCave ? 1.0 : 0.0;
    uint card = inKind & 3u;
    int material = int((inKind >> 9) & 63u); // MAT_* of the bark or the rock
    uint flower = grass ? (inKind >> 9) & 7u : FLOWER_NONE;

    // a leaf on the ground
    uint outline = grass && flower == FLOWER_NONE ? (inKind >> 12) & 15u : 0u;
    bool fallen = outline > 0u && outline < OUTLINE_SOLID;
    vec2 uv = inUv;
    float lot = fallen ? pieceLot(uv) : 0.0;

    // leaves carry crown-bent shading normals (both faces shade alike, the canopy reads as a volume): no flip
    vec3 albedo = inAlbedo * inAlbedo; // stored as sqrt (gamma 2)
    float roughness = leaf ? (grass ? 0.8 : 0.5) : 0.85;
    float cavity = 1.0;

    vec3 pw = inRelPos + cameraWorld(scene);
    vec3 chunkPos = inRelPos + scene.cameraFrac.xyz; // texture space: chunk-relative (tile sizes divide 64 m)
    float distance = length(inRelPos);
    float near = 1.0 - smoothstep(25.0, 70.0, distance);
    float texDetail = 1.0 - smoothstep(150.0, 600.0, distance);

    // leaf cards: cluster textures (their shapes are cut out in leaf_depth.frag)
    vec4 leafTex = vec4(1.0);
    // blossom, snow (leafBlue in vegetation_common.glsl): they have none of the green of the texture
    float blossom = leaf && !grass ? blossomShare(inAlbedo) : 0.0;
    if (leaf && !grass && !inCave) albedo *= mix(LEAF_REFLECTANCE, BLOSSOM_REFLECTANCE, blossom);

    // not the seagrass, which is dark already
    if (leaf && grass && pw.y > SEA_LEVEL && ((inKind >> 12) & 15u) == 0u) albedo = grassReflectance(albedo);
    if (leaf && card < 3u) {
        // a twig in flower has its own colours
        bool petals = !grass && (inKind & LEAF_BLOSSOM) != 0u;
        if (petals) albedo = mix(albedo, vec3(0.80, 0.64, 0.69), 0.55);
        int layer = leafLayer(inKind);
        leafTex = texture(matAlbedo, vec3(inUv, float(layer)));
        vec4 surf = texture(matSurface, vec3(inUv, float(layer)));
        n = perturbNormal(n, inRelPos, inUv, vec3(surf.xy * 2.0 - 1.0, 1.0) * vec3(0.8, 0.8, 1.0));
        vec3 detail = leafTex.rgb / max(materialMean(leafCardLayer(inKind)), vec3(0.02));
        albedo *= mix(detail, vec3(dot(detail, vec3(0.2126, 0.7152, 0.0722))), petals ? 0.0 : blossom);
        roughness = surf.b;
        cavity = surf.a;
    }
    if (fallen && outline != OUTLINE_NEEDLES) {
        // dry leaves are folded along the midrib and rolled up, each in its own way; the veins stand out of them
        float fine = 1.0 - smoothstep(4.0, 9.0, distance), across = abs(uv.x), t = 2.0 * uv.y - 1.0;
        float fold = mix(-0.35, 1.0, fract(lot * 0.618 + 0.1)), roll = mix(-1.0, 1.0, fract(lot * 0.382 + 0.3));
        bool feathered = outline == OUTLINE_OVATE || outline == OUTLINE_OAK;
        float rows = uv.y * 8.0 - 2.4 * across + (uv.x < 0.0 ? 0.5 : 0.0), beside = 2.0 * abs(fract(rows) - 0.5);
        float vein = feathered ? smoothstep(0.82, 1.0, beside) * (1.0 - smoothstep(0.35, 0.55, across)) : 0.0;
        float rib = outline == OUTLINE_PETAL || outline == OUTLINE_GINKGO ? 0.0 : 1.0 - smoothstep(0.015, 0.045, across);
        vec2 slope = vec2(fold * (0.35 * sign(uv.x) + 0.9 * uv.x), roll * t + (feathered ? 0.30 * fine * sin(FLOWER_TURN * rows) : 0.0));
        n = perturbNormal(n, inRelPos, inUv, vec3(-slope, 1.0));
        albedo *= 1.0 + fine * (0.55 * rib + 0.28 * vein - 0.10) + 0.25 * (fract(lot * 0.79) - 0.5) - 0.25 * smoothstep(0.55, 0.95, abs(t));
    } else if (leaf && grass && near > 0.0) { // blades are folded along a pale midrib, the leaflets of a fern have one each
        bool fern = (inKind & 32u) != 0u;
        float across = abs(uv.x);
        float leaflet = fract(uv.y * 13.0 - across * 1.3 + (inUv.x < 0.0 ? 0.5 : 0.0)) - 0.5; // see grass_depth.frag
        vec3 fold = fern ? vec3(0.0, -leaflet * 1.4, 1.0) : vec3(-0.55 * inUv.x, 0.0, 1.0);
        n = normalize(mix(n, perturbNormal(n, inRelPos, inUv, fold), near));
        float rib = 1.0 - smoothstep(0.05, 0.18, fern ? min(across, abs(leaflet)) : across);
        albedo *= 1.0 + near * (0.35 * rib - 0.12);
    }
    // side of a bank of snow on a stone or a log; how dark the hollows of the snow texture make it in the mean
    float bankSide = 0.0, hollows = 1.0;

    // procedural world-space variation (trees are static)
    if (crystal) {
        // clear, with the light deep inside: the edges and the tips are brighter
        albedo = mix(vec3(0.30), crystalColor(pw), 0.6) * (0.8 + 0.2 * inAlbedo.r);
        roughness = 0.12;
    } else if (inMaterial == MATERIAL_BARK && rock) {
        // the few bits of the vertex colour turn dark greys yellow or violet: brightness only
        bool basalt = dry && inAlbedo.g < 0.36;
        if (basalt) albedo = inAlbedo.g * inAlbedo.g * vec3(1.0, 0.98, 1.0);

        // a heap at a foot (not a burrow or a dried puddle) is the ground around it, with more leaves or snow on it toward the middle
        int below = mound ? int(inKind >> 15 & 63u) - 1 : -1;
        bool heap = below >= 0;
        ivec4 layers = ivec4(material, 0, 0, 0);
        vec4 weights = vec4(1.0, 0.0, 0.0, 0.0);
        vec3 covering = vec3(0.0);
        float snowy = 0.0;
#ifndef GRASS_PASS
        if (mound) {
            float white = 0.0;
            if (below != MAT_SNOW) albedo = rimedSoil(albedo, pw, 1.0, white);
            if (heap) {
                // as much of it lies around the heap as shadeTerrainEx shows there
                float covered = float(inKind >> 23 & 63u) / 63.0, shade = inUv.x - 100.0;
                bool snowed = (inKind & 1u << 21) != 0u;
                if (snowed) {
                    covering = SNOW_ALBEDO * shade;
                } else {
                    covered *= below == MAT_LITTER ? 0.0 : 0.8 * smoothstep(0.0, 0.35, gradientNoise(vec3(pw.xz / 7.0, 9.1), 107u));
                    covering = mix(mix(vec3(0.085, 0.060, 0.030) * shade, albedo, 0.45), RIME_ALBEDO, white);
                }

                // its rim is torn and has no edge
                float torn = chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(448), 238u);
                if (material != below) covered = mix(covered, 1.0, smoothstep(0.15, 0.70, inHeight + 0.5 * torn));
                layers = ivec4(below, snowed ? MAT_SNOW : MAT_LITTER, 0, 0);
                weights = vec4(1.0 - covered, covered, 0.0, 0.0);
                snowy = below == MAT_SNOW ? 1.0 : snowed ? covered : 0.0;
            }
        }
#endif

        // boulders: triplanar rock layer tinted by the vertex colour
        vec4 tints[4] = vec4[4](vec4(albedo, 1.0), vec4(covering, 1.0), vec4(0.0), vec4(0.0));
        vec3 texturePos = chunkPos;

        // ripples, cracks and the cushions of moss go on in the ground around a heap, whose tiles are shuffled: the same ones, drawn by
        // their shares instead of mixed. The sampling of the ground itself would cost every other plant time (measured), and nobody
        // sees it in leaves
        if (heap && (below == MAT_SAND || below == MAT_RED_SAND || below == MAT_CRACKED || below == MAT_MOSS)) {
            vec2 tiles = materialTilesPerChunk(below);
            Tiling tiling = stochasticTiling(chunkPos.xz * tiles / 64.0, scene.cameraChunk.xz * ivec2(tiles));
            float lot = interleavedGradientNoise(gl_FragCoord.xy, floor(scene.cameraFrac.w * 60.0)) * dot(tiling.weights, vec3(1.0));
            vec2 offset = tiling.offsets[lot < tiling.weights.x ? 0 : lot < tiling.weights.x + tiling.weights.y ? 1 : 2];
            texturePos.xz += offset * 64.0 / tiles;
        }
        vec3 tilePos = texturePos;

        // a mound has its shape already
        float nearby = (inKind & SNOW_BANK) == SNOW_BANK ? 0.0 : mound ? 1.0 - smoothstep(3.0, 5.0, distance) : 1.0 - smoothstep(6.0, 10.0, distance);
        if (nearby > 0.0) {
            float strength = heap ? smoothstep(0.45, 0.7, max(weights.x, weights.y)) : 0.7;
            Relief relief = reliefOf(weights.y > weights.x ? layers.y : layers.x, tilePos, n, dFdx(inRelPos), dFdy(inRelPos), scene.cameraChunk.xyz, strength * nearby, false);
            float height;
            if (relief.depth > 0.001) texturePos = reliefPoint(relief, tilePos, n, -inRelPos / max(distance, 1e-3), height);
        }
        Surface srf = triplanarMaterials(texturePos, n, dFdx(inRelPos), dFdy(inRelPos), scene.cameraChunk.xyz,
                                         layers, weights, tints, texDetail, false);
        albedo = srf.albedo;
        n = srf.normal;
        roughness = srf.roughness;
        cavity = srf.ao;
        float uneven = 1.0;

        // one deep hollow of the texture on every stone and drift of a place would be known again: they keep little of it
        if (snowy > 0.0) {
            // the mean of those, and of the finer ones that the texture gets near the eye
            hollows = textureLod(matSurface, vec3(0.5, 0.5, float(MAT_SNOW)), 16.0).a;
            float texels = min(length(dFdx(inRelPos)), length(dFdy(inRelPos))) * float(textureSize(matAlbedo, 0).x) * materialTilesPerChunk(MAT_SNOW).y / 64.0;
            hollows *= mix(1.0, hollows, texDetail * (1.0 - smoothstep(0.2, 0.7, texels)));

            // but at the rim of a drift they go on as in the snow around it, or its outline would be seen. Low sun shows only their slopes
            float even = snowy * (heap && (inKind & 32u) == 0u ? smoothstep(-0.05, 0.50, inHeight) : 1.0);
            albedo = mix(albedo, SNOW_ALBEDO, 0.75 * even);
            n = normalize(mix(n, geomN, (heap ? 0.35 * snowy + 0.55 * even : 0.65 * snowy)));
            cavity = mix(cavity, hollows, 0.75 * even);
        }

        // the ridges of the snow around a drift go on over it
        if (snowy > 0.0) n = snowRelief(chunkPos, scene.cameraChunk.xyz, n, 0.11 * snowy, distance, uneven);

        // on the sides of a stone or a log they would be drawn out to stripes: see below
        if (heap && (inKind & 32u) != 0u) {
            bankSide = 1.0 - smoothstep(0.84, 0.97, geomN.y);
            uneven = mix(uneven, 1.0, bankSide);
        }
        if (snowy < 1.0 && (!inCave || dry)) n = surfaceRelief(chunkPos, scene.cameraChunk.xyz, n, heap ? 0.22 * (1.0 - snowy) : basalt || mound ? 0.18 : 0.45, heap ? 0.0 : 1.0, distance, uneven);
#ifndef GRASS_PASS
        if (heap) albedo *= mix(1.0, uneven, 0.5);
#endif
        cavity *= uneven;
        if (basalt) {
            n = vesicles(chunkPos, scene.cameraChunk.xyz, n, 1.0, distance, albedo, cavity);
            roughness = 0.70;
        }
        if (inCave && !dry) {
            // ice is smoother than the rock
            vec3 rough = caveRoughness(chunkPos, scene.cameraChunk.xyz, n, distance, cavity);
            n = ice ? normalize(mix(n, rough, 0.25)) : rough;
            // water runs over all of them: never quite dry
            caveSurface(pw, geomN, max(caveWetness(pw, worldSeed(scene)), 0.5), albedo, n, roughness);
            if (ice) roughness = 0.14;
            else albedo *= flowstone(pw);
        }
        // none on ice
        float moss = inCave || inAlbedo.b > 0.8 || mound ? 0.0 : smoothstep(0.55, 0.9, n.y) * smoothstep(-0.1, 0.4, gradientNoise(pw * 0.6, 208u));

        // nor in dry lands
        if (moss > 0.0) moss *= smoothstep(0.15, 0.40, surfaceAt(pw.xz).humidity);
        albedo = mix(albedo, vec3(0.10, 0.16, 0.05), moss * 0.7);
    } else if (inMaterial == MATERIAL_BARK) {
        float moss = grass ? 0.0 : float((inKind >> MOSS_SHIFT) & 15u) / 15.0;
        float torn = moss > 0.0 && distance < MOSS_LAYER_REACH ? chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(640, 384, 640), 239u) : 0.0;
        if (moss > 0.0 && distance < 160.0) moss = barkMoss(pw, geomN, inHeight, moss, torn);
        float mossLayer = 1.0 - smoothstep(0.8 * MOSS_LAYER_REACH, MOSS_LAYER_REACH, distance);
        if ((abs(n.y) < 0.75 || material != MAT_BARK || moss > 0.0) && texDetail > 0.0) {
            // furrows that hide each other near the eye
            vec3 texturePos = chunkPos;
            float nearby = 1.0 - smoothstep(5.0, 9.0, distance);
            if (nearby > 0.0) {
                Relief relief = reliefOf(material, chunkPos, n, dFdx(inRelPos), dFdy(inRelPos), scene.cameraChunk.xyz, nearby, false);
                float height;
                if (relief.depth > 0.001) texturePos = reliefPoint(relief, chunkPos, n, -inRelPos / max(distance, 1e-3), height);
            }
            vec4 tints[4] = vec4[4](vec4(albedo, 1.0), vec4(MOSS_COLOR, 1.0), vec4(0.0), vec4(0.0));
            float layered = moss * mossLayer;
            Surface srf = triplanarMaterials(texturePos, n, dFdx(inRelPos), dFdy(inRelPos), scene.cameraChunk.xyz,
                                             ivec4(material, MAT_MOSS, 0, 0), vec4(1.0 - layered, layered, 0, 0), tints, texDetail, false);
            albedo = srf.albedo * mix(1.0, srf.ao, 0.5);

            // the lumps of the layer stand in rows like pillows on a trunk: only a little of them
            if (layered > 0.0) albedo = mix(albedo, MOSS_COLOR * (1.0 + 0.5 * torn), 0.6 * layered);
            n = normalize(mix(srf.normal, geomN, 0.82 * layered));
            cavity = mix(srf.ao, 1.0, 0.6 * layered);
            roughness = mix(0.9, srf.roughness, texDetail);

            // timber of the mines: the pale lichen of the layer needs light, and what is smooth there would glitter in the lamp
            if (inCave) {
                const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
                vec3 wood = inAlbedo * inAlbedo;
                float pale = smoothstep(1.15, 1.6, dot(albedo, LUMA) / max(dot(wood, LUMA), 1e-4));
                albedo = mix(albedo, wood * 1.1, pale);
                roughness = max(roughness, 0.85);
            }
            if (material == MAT_BIRCH_BARK) {
                float scar = birchScar(pw, inHeight) * (1.0 - layered);
                float crust = gradientNoise(pw * vec3(28.0, 12.0, 28.0), 214u) * 0.5 + 0.5;
                albedo = mix(albedo, vec3(0.070, 0.062, 0.055) * (0.5 + 1.1 * mix(0.5, crust, near)), scar);
                roughness = mix(roughness, 0.92, scar);
            }
            albedo = mix(albedo, MOSS_COLOR, 0.8 * moss * (1.0 - mossLayer));
        } else if (abs(n.y) >= 0.75) {
            // horizontal bark-material surfaces (mushroom caps, gill undersides): soft mottling
            albedo *= 0.85 + 0.3 * (gradientNoise(pw * 2.2, 203u) * 0.5 + 0.5);
        }
    } else if (flower != FLOWER_NONE) {
        vec2 dome;
        albedo = flowerColor(flower, inUv, float((inKind >> 12) & 15u), albedo, near, dome);
        n = normalize(mix(n, perturbNormal(n, inRelPos, inUv, vec3(dome, 1.0)), near));
        roughness = 0.6;
    } else if (inMaterial == MATERIAL_FLESH && inCave && material == MAT_REDWOOD_BARK) {
        // the iron of the mines: rust in blisters, bare metal where it is worn
        float rust = gradientNoise(pw * 9.0, 218u) + 0.5 * gradientNoise(pw * 31.0, 219u);
        albedo = mix(albedo, vec3(0.115, 0.055, 0.030) * (1.0 + 0.7 * rust), 0.9 * smoothstep(-0.35, 0.25, rust));
        roughness = mix(0.42, 0.85, smoothstep(-0.35, 0.10, rust));
    } else if (inMaterial == MATERIAL_FLESH) {
        // flesh: fine fibres along the surface (soft, no fissures), gentle mottling
        float fibre = gradientNoise(vec3(pw.x * 14.0, pw.y * 1.2, pw.z * 14.0), 206u) * 0.5 + 0.5;
        float mottle = gradientNoise(pw * 1.1, 207u) * 0.5 + 0.5;
        albedo *= (0.93 + 0.12 * fibre) * (0.9 + 0.2 * mottle);
        roughness = 0.6;

        // near the eye: fungi of trees are dull and velvety above, below they have fine pores
        if (!grass && !inCave && distance < 7.0) {
            float fine = 1.0 - smoothstep(4.0, 7.0, distance), below = smoothstep(0.1, -0.4, geomN.y);
            float grain = chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(9600, 19200, 9600), 227u), patchy = chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(2560), 228u);
            float pores = smoothstep(0.05, 0.45, chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(32000), 229u)) * (1.0 - smoothstep(1.5, 3.0, distance));
            albedo *= 1.0 + fine * mix(0.55 * grain + 0.45 * patchy, 0.20 * patchy - 0.45 * pores, below);
            n = normalize(n + 0.25 * fine * (1.0 - below) * vec3(grain, 0.0, patchy));
            roughness = mix(0.6, 0.85, fine);
        }
    } else if (leaf) {
        // foliage: clump-scale hue / brightness variation (sun-bleached vs deep), fine speckle on untextured leaves
        float clump = gradientNoise(pw * 0.33, 204u) * 0.5 + 0.5;
        albedo *= mix(vec3(0.78, 0.86, 0.80), mix(vec3(1.18, 1.10, 0.85), vec3(1.12), blossom), clump);
        if (card == 3u) albedo *= 0.88 + 0.24 * (gradientNoise(pw * 5.0, 205u) * 0.5 + 0.5);
    }

#ifdef GRASS_PASS
    // pieces on the ground: dull, stones and shells a little speckled, leaves blotched
    if (flower == FLOWER_NONE && ((inKind >> 12) & 15u) != 0u) {
        roughness = leaf ? 0.75 : 0.85;
        if ((leaf || (inKind & 4u) != 0u) && near > 0.5) albedo *= 1.0 + (leaf ? 0.40 : 0.45) * chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(leaf ? 3200 : 12800), 226u);
    }
#else
    if (inMaterial == MATERIAL_BARK && inUv.x < 1.4 && !inCave) {
        // the rain splashes soil against what stands in it, moss climbs up from there: torn edges, both keep to the cracks
        float torn = chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(320), 223u) + 1.1 * (0.75 - cavity);
        vec4 soil = unpackSoil(inUv.y);
        float grown = soil.a * smoothstep(-0.35, 0.25, torn) * (1.0 - smoothstep(0.15, 1.1, inUv.x + 0.35 * torn));
        albedo = mix(albedo, vec3(0.085, 0.125, 0.035) * (1.0 + 0.8 * torn), 0.75 * grown);
        float reach = max(0.34 + 0.36 * torn, 0.06);

        // what faces up is washed by the same rain
        float splashed = 0.85 * (1.0 - smoothstep(0.35 * reach, 1.25 * reach + 0.03, inUv.x)) * (1.0 - smoothstep(-0.10, 0.50, geomN.y));
        albedo = mix(albedo, rimedSoil(soil.rgb * soil.rgb, pw, 1.0) * (0.85 + 0.4 * torn), splashed);
        roughness = max(roughness, mix(roughness, 0.92, max(splashed, grown)));
    }
#endif

    // whether a piece lies on the ground there (ground_pieces.glsl)
    bool piece = false;
#ifdef GRASS_PASS
    // twigs, leaves and stones on snow are half buried: some under it, others with a bit of it on them
    piece = flower == FLOWER_NONE && ((inKind >> 12) & 15u) != 0u && ((inKind >> 12) & 15u) != 15u;
    float snowfall = piece ? float((inKind >> 16) & 255u) / 255.0 : 0.0;
    if (snowfall > 0.0) {
        float lies = chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(320), 240u) + 0.5 * chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(2048), 241u);
        float buried = snowfall * smoothstep(-0.06, 0.10, lies + 0.10 * snowfall);
        albedo = mix(albedo, SNOW_ALBEDO, buried);
        roughness = mix(roughness, 0.9, buried);
    }
#endif

    // how much snow a shower lays on the plants where the ground stays green
    float powder = 0.0;
    if (!inCave) {
        // a film of rain: darker, and the leaves shine
        float wet = rainAt(pw.xz).x;
        if (wet > 0.0) {
            float air = surfaceAt(pw.xz).temperature - 0.0065 * max(pw.y, 0.0);
            if (!grass && (inKind & 1u << 29) != 0u) powder = wet * (1.0 - smoothstep(-1.5, 0.5, air));
            wet *= smoothstep(0.0, 1.0, air);
        }
        albedo *= 1.0 - (leaf ? 0.15 : inMaterial == MATERIAL_BARK && !rock ? 0.2 : 0.3) * wet;
        roughness = mix(roughness, min(roughness, leaf ? 0.38 : 0.45), wet);

        if (!leaf && !rock && inMaterial == MATERIAL_BARK && wet > 0.35 && distance < RUNS_FAR) {
            vec2 runs = trunkRuns(chunkPos, scene.cameraChunk.xyz, geomN, wet, scene.cameraFrac.w, distance);
            albedo *= 1.0 - 0.42 * runs.x;
            roughness = mix(roughness, 0.24, 0.8 * runs.y);
            n = normalize(mix(n, geomN, 0.25 * runs.y));
        }

        // loose ground soaks it up
        if (mound) roughness = max(roughness, 0.8);

        if (grass && inKind >> 16 != 0u) {
            // rime whitens the ends and the edges first, dew is a grey breath
            float dew = piece ? 0.0 : float((inKind >> 16) & 255u) / 255.0 * (1.0 - wet), frost = float(inKind >> 24) / 255.0 * (1.0 - wet);
            float share = leaf ? frost * (mix(0.35, 1.0, smoothstep(0.1, 0.9, uv.y)) + 0.35 * smoothstep(0.55, 0.95, abs(uv.x))) : 0.6 * frost;
            albedo = mix(mix(albedo, vec3(0.40, 0.45, 0.44), 0.30 * dew * (leaf ? mix(0.5, 1.0, uv.y) : 0.6)), vec3(0.70, 0.76, 0.84), min(share, 0.75));
            roughness = mix(roughness, 0.8, share);
        }

    }

    if (rock && !inCave && distance < 160.0) {
        float over = pw.y - waterAround(pw.xz);
        if (over < 0.5) {
            // splashed as far as the ripples reach, slime where it is always wet
            float ragged = 0.08 * gradientNoise(chunkPos * 4.0, 223u);
            float soaked = 1.0 - smoothstep(0.07, 0.17, over + ragged);
            float slime = 1.0 - smoothstep(-0.10, 0.03, over + 1.6 * ragged);
            albedo = mix(albedo, albedo * vec3(0.62, 0.66, 0.46) + vec3(0.004, 0.007, 0.001), 0.65 * slime);
            albedo *= 1.0 - 0.65 * soaked;
            roughness = mix(roughness, 0.24, 0.8 * soaked);
        }
    }

    // cushions in the crowns and the sides of the banks have the same grains and small hollows near the eye
    bool cushion = !grass && leaf && inKind == SNOW_CUSHION;
    if (cushion || bankSide > 0.0) {
        float lit;
        vec3 bumpy = snowBumps(geomN, inAlbedo, inUv.y, distance, lit);
        if (cushion) {
            // from below one sees the needles that carry it
            bool under = dot(geomN, inRelPos) > 0.0;
            albedo = under ? SNOW_UNDERSIDE : SNOW_ALBEDO;
            roughness = 0.9;
            n = bumpy;
            cavity = lit;

            // too thick for much light from behind, which would be green
            leafTex.a = 0.1;
        } else {
            n = normalize(mix(n, bumpy, bankSide));
            albedo = mix(albedo, SNOW_ALBEDO, bankSide);
            cavity = mix(cavity, hollows * lit, bankSide);
        }
    }

    // the last layer: snow. Not on what the ground lays against the foot of a plant, that has its own
    if (!grass && !inCave && !mound) {
        float load = float(inKind >> 23 & 63u) / 63.0;
        if (load > 0.0 || powder > 0.0) {
            float snow = 0.0, relief = 1.0;
            vec3 bank = geomN;
            float across = 0.0;
            if (leaf) {
                vec3 face = normalize(cross(dFdx(inRelPos), dFdy(inRelPos)));
                if (dot(face, inRelPos) > 0.0) face = -face;

                // most along the twig in the middle of the card, the tips of the needles stick out of it
                float needles = card < 3u ? leafTex.g / max(materialMean(leafCardLayer(inKind)).g, 0.02) - 1.0 : 0.0;
                float rim = 0.75 * (single || card == 3u ? 0.4 : abs(2.0 * inUv.x - 1.0));
                if (card < 3u && !single && leafCardLayer(inKind) == MAT_NEEDLES) {
                    float along;
                    across = needlePlace(inUv, along);

                    // toward the tip the bank gets narrower
                    rim = 1.4 * smoothstep(0.25, 0.90, abs(across) + 0.75 * smoothstep(0.65, 1.0, along));
                } else if (load > 0.0 && distance < 60.0) {
                    // broad leaves keep it one by one
                    rim += 1.1 * chunkNoise(inRestPos + scene.cameraFrac.xyz, scene.cameraChunk.xyz, ivec3(640), 231u) * (1.0 - smoothstep(35.0, 60.0, distance));
                }
                float torn = 0.30 - rim + 0.45 * needles;
                if (load > 0.0) snow = snowOpacity(load) * snowOnLeaves(load, face, torn + 0.7 * gradientNoise(pw * 0.9, 204u), distance);

                // few flakes stay, they lie in spots along the twigs. The snow of a load of 0.4 hides them
                if (powder > 0.0 && load < 0.4) {
                    float spots = distance < 40.0 ? chunkNoise(chunkPos, scene.cameraChunk.xyz, ivec3(512), 231u) * (1.0 - smoothstep(25.0, 40.0, distance)) : 0.0;
                    snow = max(snow, 0.55 * powder * smoothstep(0.55, 0.85, face.y + torn - 0.85 + spots));
                }

                // the needles beneath shape it: hollows between them, near the eye
                relief = 1.0 + near * clamp(0.55 * needles, -0.40, 0.08);

                // and it lies on the twig as a rounded bank, not as a flat sheet. perturbNormal turns the slope around where the normal faces the eye
                float lean = dot(geomN, face) > 0.0 ? -0.9 : 0.9;
                if (load > 0.0 && near > 0.0 && across != 0.0) bank = perturbNormal(geomN, inRelPos, inUv, vec3(lean * near * clamp(across, -1.0, 1.0), 0.0, 1.0));
            } else if (load > 0.0) {
                snow = snowOpacity(load) * snowOnSolid(load, chunkPos, scene.cameraChunk.xyz, geomN, rock, distance);
            }
            albedo = mix(albedo, SNOW_ALBEDO * relief, snow);
            roughness = mix(roughness, 0.9, snow);
            cavity = mix(cavity, 1.0, snow);
            n = normalize(mix(n, bank, (across == 0.0 && leaf ? 0.4 : 0.8) * snow));

            // less light comes through
            leafTex.a *= 1.0 - 0.7 * snow;
        }
    }

    vec3 light = inMaterial == MATERIAL_GLOW ? MUSHROOM_GLOW : vec3(0.0);
    if (inMaterial == MATERIAL_FLESH && flower == FLOWER_NONE) {
        // glowing warts: cyan vertices (g > r) blend smoothly across triangles -> round spots
        float glow = smoothstep(0.08, 0.2, inAlbedo.g - inAlbedo.r);
        light = MUSHROOM_GLOW * glow;
        albedo = mix(albedo, vec3(0.85, 0.95, 0.92), glow);
    }
    if (crystal) {
        float rim = 1.0 - max(dot(n, -inRelPos / max(distance, 1e-3)), 0.0);
        float clouded = 0.6 + 0.8 * smoothstep(-0.3, 0.4, gradientNoise(pw * 1.6, 209u));
        light = crystalColor(pw) * CRYSTAL_GLOW * clouded * (0.25 + 0.9 * rim * rim + 0.7 * inHeight * inHeight);
    }
    if ((cameraFlags(scene) & CAMERA_IN_ROCK) != 0u) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    if (rock) n = visibleNormal(n, -inRelPos / max(distance, 1e-3));

    vec3 sunDir = KEY_DIR; // the moon at night
    vec3 p = pw;
    float visibility = 0.0;
    float ndl = dot(n, sunDir);
    float back = leaf || flower != FLOWER_NONE ? max(-ndl, 0.0) : 0.0;

    // what is left of a limb gets light from the sunlit trunk as well: from beside the stub, where its own shadow does not lie
    bool stub = !grass && inMaterial == MATERIAL_BARK && inUv.x > 0.5 * (100.0 + TRUNK_BESIDE);
    vec3 trunkN = stub ? vec3(sin(inUv.y), 0.0, cos(inUv.y)) : vec3(0.0);
    float trunkLit = max(dot(trunkN, sunDir), 0.0);
    bool away = ndl <= 0.0 && trunkLit > 0.0;
    if ((max(ndl, 0.0) > 0.0 || back > 0.0 || trunkLit > 0.0) && KEY_ON &&
        (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u) {
        // leaves: offset along the face toward the sun so the leaf itself does not occlude its translucency.
        // From the rest position: the plants of the TLAS bend less than the drawn ones, a ray from the swaying surface would start
        // in front of and behind its own leaves in turn (flickering self-shadows)
        // A heap lies a hand over the ground, whose folds would throw dead straight shadows on it where the sun is low
        vec3 lit = away ? trunkN : dot(geomN, sunDir) >= 0.0 ? geomN : -geomN;
        visibility = sunVisibility(inRestPos + (away ? 0.14 * normalize(cross(trunkN, sunDir) + 1e-4) : vec3(0.0)), lit, sunDir, mound && (inKind & 32u) == 0u ? 2.5 : 0.0);
    } else if ((cameraFlags(scene) & RENDER_NO_SHADOWS) != 0u) {
        visibility = 1.0 - underground;
    }
    if (visibility > 0.0) visibility *= distantShadow(p, sunDir);
#ifdef GRASS_PASS
    // shadow of an animal
    visibility *= 1.0 - float((inKind & 16u) >> 4 | (inKind & 448u) >> 5) / 15.0;
#else
    float beside = 1.0;
    if ((inKind & 1u << 31) != 0u && !inCave) visibility *= mammalShadow(scene.cameraChunk.xyz, inRestPos + scene.cameraFrac.xyz, sunDir, beside);
#endif

    float lent = trunkLit * visibility * (0.45 - 0.45 * dot(geomN, trunkN));

    // the bumps of the bark still catch light where the trunk turns away from the sun: it fades out toward its own shadow
    if (!leaf && flower == FLOWER_NONE) visibility *= mound ? smoothstep(-0.05, 0.1, dot(geomN, sunDir)) : smoothstep(0.0, 0.25, dot(geomN, sunDir));

    // the rays first: whatever is known before them has to be kept over them
    vec3 v = -inRelPos / max(distance, 1e-3);
    float canopy = leaf && !grass ? max(mix(0.7, 1.0, smoothstep(0.0, 1.0, inHeight / 12.0)), 0.88 - 0.06 * inHeight) : (grass ? mix(0.18, 1.0, smoothstep(0.0, 9.0, inHeight)) : inCave ? 1.0 : 0.8);
    float exposed = leaf || grass ? canopy : rtAmbientOcclusion(inRestPos, geomN, distance);

    // the normals of leaves are those of the crown: the lamp beside the eye lights the side one sees of them, and its ray starts in front
    // of their own card, which it would hit where the card is seen from its edge
    float seenSide = leaf && dot(geomN, v) < 0.0 ? -1.0 : 1.0;
    vec3 lampN = seenSide * n;
    if (leaf) lampN = normalize(lampN + max(0.35 - dot(lampN, v), 0.0) * v);
    vec3 lamp = headlampLight(inRelPos, inRestPos + (leaf ? min(0.25, 0.5 * distance) : 0.0) * v, lampN, seenSide * geomN, v, albedo, roughness, vec3(leaf ? 0.05 : 0.04), underground * exposed);

    // what stands in the water: seagrass, weed (grass.vert), stones
    bool weed = grass && flower == FLOWER_NONE && ((inKind >> 12) & 15u) == 15u;
    float waterLevel = weed || (rock && !inCave && distance < 160.0) ? waterAround(p.xz) : grass ? SEA_LEVEL : -1e9;
    bool submerged = p.y < waterLevel;
    vec3 absorbed = submerged ? waterAbsorption(waterLevel - p.y) : vec3(1.0);

    // no waves under the ice of a lake
    float lid = 1.0;
    if (submerged) {
        float airT = waterLevel > SEA_LEVEL ? iceTemperature(p.xz, surfaceAt(p.xz), waterLevel) : 0.0;
        if (airT < LAKE_FREEZES) lid = iceLight(snowOnIce(p.xz, airT));
        visibility *= lid < 1.0 ? lid : mix(caustics(p, waterLevel, sunDir, scene.cameraFrac.w, distance), 0.25, waterMud(scene));
    }
    vec3 sun = KEY_COLOR * visibility * absorbed;
    // translucency: thin leaves / blades pass warm-green light through
    vec3 direct = sun * ((mound ? roughDiffuse(n, v, sunDir) : max(ndl, 0.0)) + back * (grass ? 0.3 : 0.45) * (flower != FLOWER_NONE ? vec3(1.2) : mix(vec3(0.9, 1.1, 0.6), vec3(1.1, 0.8, 0.9), blossom)) * (grass ? 1.0 : leafTex.a));
    vec3 spec = sun * ggxSpecular(n, v, sunDir, roughness, vec3(leaf ? 0.05 : 0.04), mound ? grazingReflectance(roughness) : 1.0) * (grass ? 0.35 : 1.0);

    // ambient: probe GI (or sky), canopy self-occlusion inside crowns, contact AO on wood / rock
    // The leaves of a low shrub get light from all sides, those of a high crown keep their dark lower side
    float through = leaf && !grass ? mix(0.38, 0.15, smoothstep(2.0, 7.0, inHeight)) : 0.0;
    // and hold their faces up to the sky, whatever the side of the shrub: the normals of the cards are those of the crown
    float raised = leaf && !grass ? 0.8 * (1.0 - smoothstep(2.0, 7.0, inHeight)) : 0.0;
    const vec3 UP = vec3(0.0, 1.0, 0.0);
    vec3 sky = ambientIrradiance(inRelPos, mix(n, UP, raised), mix(geomN, UP, raised), underground, mix(through, 0.15, raised)) * canopy * cavity;
    // thin leaves also pass the light arriving on their back side (diffuse transmission of the sky / bounce)
    if (leaf && !grass) sky *= 1.0 + 0.5 * leafTex.a;
    if (!leaf && !grass) sky *= exposed;

    // near the eye: petals are lit mostly by other petals, shaded ones stay pink above a green meadow
    if (leaf && !grass && !cushion && blossom > 0.0) {
        float petals = smoothstep(1.06, 1.14, inAlbedo.b / max(inAlbedo.g, 0.02));
        sky = mix(sky, dot(sky, vec3(0.2126, 0.7152, 0.0722)) * vec3(1.07, 0.97, 1.03), 0.75 * petals * (1.0 - smoothstep(12.0, 50.0, distance)));
    }

    // from afar: snow in a crown is lit mostly by other snow, not by the blue sky
    if (!grass && leaf && (inKind >> 23 & 63u) != 0u) {
        sky = mix(sky, vec3(dot(sky, vec3(0.2126, 0.7152, 0.0722))), 0.6 * smoothstep(0.08, 0.35, albedo.b) * smoothstep(60.0, 160.0, distance));
    }
    sky *= absorbed * lid;
    vec3 ambient = sky + KEY_COLOR * albedo * lent;
#ifndef GRASS_PASS
    ambient *= beside;
    // canopy above does not hold for mounds, they are ground. Where things go into it hardly any light comes from below
    if (mound) ambient *= 1.25;
    if (inMaterial == MATERIAL_BARK && inUv.x < 0.3) ambient *= mix(0.8, 1.0, smoothstep(0.0, 0.3, inUv.x));
#endif
    const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);

    // how much of the sky is seen from here
    float open = min(dot(sky, LUMA) / max(dot(SKY_AMBIENT, LUMA), 1e-5), 1.0);
    if (submerged) {
        spec = vec3(0.0); // water on both sides of the wax: hardly any reflection
    } else if (leaf && distance < 120.0) { // the waxy side of the leaves mirrors the sky, as far as it is open here
        spec += reflectedAmbient(inRelPos, reflect(-v, n), 0.0) * envBrdfApprox(vec3(0.04), roughness, max(abs(dot(n, v)), 1e-3)) *
                open * (grass ? 0.2 : 0.4) * (1.0 - smoothstep(80.0, 120.0, distance));
    }
    vec3 color = albedo * (direct + ambient) + spec + light;

    // caves drip; outside the water on bark and stones mirrors what the crowns leave of the sky
    if (roughness < 0.6 && (inCave || (!leaf && !submerged && inMaterial == MATERIAL_BARK))) {
        color += reflectedAmbient(inRelPos, reflect(-v, n), underground) * (inCave ? 1.0 : open) *
                 envBrdfApprox(vec3(0.04), roughness, max(dot(n, v), 1e-3)) * cavity * (1.0 - smoothstep(0.35, 0.6, roughness));
    }
    color += lamp;
    if (grass && inKind >> 16 != 0u && distance < 30.0) {
        // drops hang at the blades, crystals of ice stand on them; the points stay on the blade in the wind
        float dew = piece ? 0.0 : float((inKind >> 16) & 255u) / 255.0, frost = float(inKind >> 24) / 255.0;
        vec3 at = inRestPos + scene.cameraFrac.xyz, halfway = normalize(v + sunDir);
        bool drops = dew > frost;
        float against = smoothstep(0.2, 0.95, dot(-v, sunDir));
        Sparkle sparkle = drops ? Sparkle(0.3 * dew, 0.05 * (0.3 + 1.5 * against), 5.0) : Sparkle(0.5 * frost, 0.003, 4.0);
        float reach = 1.0 - smoothstep(drops ? 8.0 : 18.0, drops ? 12.0 : 30.0, distance);
        if (visibility > 0.0 && reach > 0.0) color += sun * reach * glints(at, scene.cameraChunk.xyz, n, halfway, distance * PIXEL, sparkle);
    }
    if ((cameraFlags(scene) & RENDER_DEBUG_GI) != 0u) color = vec3(0.5) * ambient;
    if (submerged) color = submergedView(color, inRelPos, p, absorbed, scene);
    outColor = vec4(sceneFog(color, inRelPos, scene), shadowAlpha);
}
