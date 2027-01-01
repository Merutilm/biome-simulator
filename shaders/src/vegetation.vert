#version 460
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_control_flow_attributes : require
//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-26.
//
// Vegetation: vertex pulling from the vegetation pool (gl_VertexIndex = index + mesh base), per-instance yaw / scale /
// position relative to the camera's LOD-0 chunk (the same transform as the TLAS instance).

#include "scene_common.glsl"
#include "vegetation_common.glsl"
#include "flowers.glsl"
#include "leaf_kind.glsl"
#include "wind.glsl"
#include "density.glsl"
#include "climate.glsl"
#include "ground_pieces.glsl"
#include "ground_soil.glsl"

layout (push_constant) uniform Push { ScenePush scene; };
layout (std430, set = 0, binding = 0) readonly buffer Vertices { VegetationVertex vertices[]; };
layout (std430, set = 0, binding = 1) readonly buffer Instances { VegetationInstance instances[]; };

layout (location = 0) out vec3 outRelPos;
layout (location = 1) out vec3 outNormal;
layout (location = 2) out vec3 outAlbedo;
layout (location = 3) flat out uint outMaterial;
layout (location = 4) out float outHeight; // canopy occlusion term (m above the root)
layout (location = 5) out vec2 outUv;      // leaf cards: card uv (u across, v base -> tip)
layout (location = 6) flat out uint outKind; // bits 0-1 leaf card variant (3 none), 2 rock instance, 3 grass, 4 in a cave, 5 LEAF_BLOSSOM, 6 ice, 7 crystal, 8 dry, 9-14 MAT_* of the bark or the rock, 15-17 LeafShape, 18-21 moss, 22 LEAF_SINGLE, 23-28 load of snow, 29 frozen, 30 mound, 31 beside an animal; mounds: 15-20 MAT_* of the ground + 1, 21 snow covers it, 23-28 how much of it is covered
layout (location = 7) out vec3 outRestPos; // where the TLAS has this point: as the tree leans as a whole, without the bending of the branches

layout (location = 8) out vec2 outFlow; // MF_FLOW

invariant gl_Position; // the depth pass and the shading pass must agree exactly

/** Place in the world (x, z) of a point relative to the camera. */
vec2 worldPlace(vec3 rel) { return rel.xz + scene.cameraFrac.xz + vec2(scene.cameraChunk.xz) * 64.0; }

/** Force of the wind on the plants at a place in the world. */
float plantWind(vec2 worldXZ, float time) { return windForce(worldXZ, time, galeShare(stormLevel(scene))); }

/** Way of a vertex of a plant in the wind. worldXZ: where it is without, gust: plantWind there. */
vec3 plantSway(VegetationVertex v, VegetationInstance inst, vec2 worldXZ, float gust, float time) {
    // the plant bends with the square of the height (trunk stiff at the root), a thin trunk farther than a thick one,
    // whose branches and leaves move less, too; leaves flutter on top; logs and rocks lie still. In a gale the branches
    // whip, the more the farther they reach from the trunk. The level of the storm changes how far things move, never
    // how fast: times the running time that would throw them about
    float flexible = inst.params.z * 5.0;
    float supple = sqrt(flexible);
    float hgt = max(v.position.y * inst.params.x, 0.0);
    float gale = galeShare(stormLevel(scene));
    float phase = dot(worldXZ, vec2(0.11, 0.07));
    float k = flexible * hgt * hgt * 0.0011 / (1.0 + hgt * hgt / 1225.0) * gust * (1.0 + 0.25 * sin(time * 1.7 + phase));
    vec3 whip = vec3(0.0);
    if (gale > 0.0) {
        k *= 1.0 + gale * (1.2 + 0.5 * sin(time * 2.3 + phase * 3.0) + 0.2 * sin(time * 3.9 + phase * 5.0));
        float reach = min(length(v.position.xz) * inst.params.x, hgt);
        whip = vec3(sin(time * 4.3 + dot(v.position, vec3(0.9, 0.6, 0.4)) + phase * 7.0),
                    sin(time * 5.9 + dot(v.position, vec3(-0.5, 0.8, 1.1)) + phase * 9.0),
                    cos(time * 4.9 + dot(v.position, vec3(0.7, -0.7, 0.8)) + phase * 7.0)) *
               vec3(0.7, 1.0, 0.7) * 0.025 * supple * gale * gust * reach;
    }

    // the farther it bends the more it resists: no more than about a third of its height
    k /= 1.0 + k / (0.35 * hgt + 0.01);
    vec3 flutter = vec3(0.0);
    if ((v.packed >> 30) == 1u) {
        flutter = vec3(sin(time * 6.1 + dot(v.position, vec3(5.3, 3.1, 4.7))), 0.0,
                       cos(time * 5.3 + dot(v.position, vec3(3.7, 4.9, 2.3)))) * 0.025 * supple * gust * min(hgt * 0.3, 1.0);
    }
    return whip + windLean(hgt, k) + flutter;
}

#include "tree_details.glsl"

/** m: a corner of the ground under a mound above the plane through its middle (GroundRelief in GroundPlacement.hpp). */
float reliefCorner(uint relief, ivec2 corner) {
    corner = clamp(corner, ivec2(0), ivec2(5));
    int k = corner.y * 6 + corner.x, word = k / 3;
    VegetationInstance r = instances[relief];
    float three = word < 4 ? r.positionYaw[word] : word < 8 ? r.params[word - 4] : r.foot[word - 8];
    return 0.005 * float(int(floatBitsToUint(three) >> uint(10 * (k % 3)) & 1023u) - 516);
}

/** The ground under a mound above that plane, from: m beside the middle. The slope is as smooth as that of the drawn ground. */
float reliefUnder(uint relief, vec2 from, out vec2 slope) {
    const float VOXEL = 2.0;
    vec2 place = (from + instances[relief].lean) / VOXEL;
    ivec2 cell = clamp(ivec2(floor(place)), ivec2(0), ivec2(4));
    vec2 f = place - vec2(cell);
    float height = 0.0;
    slope = vec2(0.0);
    [[dont_unroll]] for (int i = 0; i < 4; ++i) {
        ivec2 side = ivec2(i & 1, i >> 1), at = cell + side;
        float share = mix(1.0 - f.x, f.x, float(side.x)) * mix(1.0 - f.y, f.y, float(side.y));
        height += share * reliefCorner(relief, at);
        slope += share / (2.0 * VOXEL) * vec2(reliefCorner(relief, at + ivec2(1, 0)) - reliefCorner(relief, at - ivec2(1, 0)),
                                              reliefCorner(relief, at + ivec2(0, 1)) - reliefCorner(relief, at - ivec2(0, 1)));
    }
    return height;
}

// far_plants.vert is this file with FAR_PLANTS (compile.sh), for the coarse plants of GPCVegetationOpaque: nothing lies or hangs there
#ifdef FAR_PLANTS
const bool FAR = true;
#else
const bool FAR = false;
#endif

void main() {
    VegetationVertex v = vertices[gl_VertexIndex];
    VegetationInstance inst = instances[gl_InstanceIndex];
    mat3 rotation = yawRotation(inst.positionYaw.w) * tiltRotation(plantTilt(inst));
    vec3 stretch = vec3(1.0, verticalScale(inst), 1.0);
    uint kind = instanceKind(inst);

    // without the wind
    vec3 rest = inst.positionYaw.xyz - scene.cameraFrac.xyz + rotation * (v.position * inst.params.x * stretch);
    outRestPos = rest;

    // mounds and roots follow the ground, a surface of second degree, and sink into it far away: foot.z = m to the camera + 64 cm
    // burrows have no soil, they stand like a rock
    bool lying = !FAR && (kind == KIND_GROUND || kind == KIND_ROOT) && inst.foot.w >= 0.0;
    vec3 base = inst.positionYaw.xyz - scene.cameraFrac.xyz;
    vec2 from = rest.xz - base.xz;

    // a mound reaches over folds of the ground: that is known by its corners
    bool heap = lying && kind == KIND_GROUND && inst.params.y >= 256.0;
    uint relief = heap ? uint(inst.twist) : 0u;
    float squeezed = 1.0;
    if (heap) {
        // beyond the foot of a large thing it is narrower than its mesh
        float beyond = length(v.position.xz) - 1.0;
        squeezed = beyond > 0.0 ? instances[relief].twist : 1.0;
        from *= (1.0 + max(beyond, 0.0) * squeezed) / (1.0 + max(beyond, 0.0));
        rest.xz = base.xz + from;
    }
    vec2 groundSlope = inst.foot.xy;
    float foot = FAR || inst.foot.w < 0.0 || lying || length(base) > 45.0 ? 100.0 : rest.y - base.y - inst.foot.z - dot(inst.foot.xy, from) + 3.0 * smoothstep(33.0, 45.0, length(base));

    // how much higher than its mesh a mound stands here, and the slope that this adds
    float grown = 1.0;
    vec2 grownSlope = vec2(0.0);
    if (lying) {
        // thin things: the soil only on their lowest parts
        if (kind == KIND_ROOT) foot = 7.0 * (rest.y - base.y) + 0.10;

        // what slides down is held up above the trunk or the rock and missing below it; in the middle neither, where no wall may stand
        if (kind == KIND_GROUND && rest.y > base.y) {
            float side = length(from), away = max(side, inst.params.x), uphill = 1.2 * dot(from, inst.foot.xy) / away, up = rest.y - base.y;
            grown += clamp(uphill, -0.7, 0.8);
            if (abs(uphill - 0.05) < 0.75) grownSlope = up * (1.2 * inst.foot.xy - (side < away ? vec2(0.0) : from * uphill / away)) / away;
            rest.y = base.y + up * grown;
        }
        vec2 bent = 2.0 * inst.lean * from + inst.twist * from.yx;
        rest.y += dot(inst.foot.xy, from) + (heap ? reliefUnder(relief, from, bent) : 0.5 * dot(bent, from));
        groundSlope += bent;
        float gone = smoothstep(0.0, 8.0, length(base) - mod(inst.foot.z, 64.0));

        rest.y -= 0.01 * floor(inst.foot.z / 64.0) * gone;
        outRestPos = rest;
    }

    // the instance of the TLAS leans and turns with the wind: the rays start from there. What lies has its curvature in these numbers
    if (kind == KIND_PLANT && inst.twist != 0.0) {
        vec3 local = v.position * inst.params.x;
        outRestPos = inst.positionYaw.xyz - scene.cameraFrac.xyz + yawRotation(inst.positionYaw.w + inst.twist) * local + vec3(inst.lean.x, 0.0, inst.lean.y) * local.y;
    }

    // cushions of snow sink into their host by their thickness, and a little farther
    bool cushion = !FAR && (inst.snow & 1u << 24) != 0u;
    bool fallen = false;
    if (cushion) {
        uint bough = v.packed >> 16 & 31u;
        fallen = bough < 16u && (inst.snow >> (8u + bough) & 1u) != 0u;
        float thickness = float(v.packed >> 21 & 31u) / 31.0 * SNOW_THICKEST;
        float sunk = (thickness + 0.03) * inst.params.x * (1.0 - float(inst.snow >> 25) / 127.0);
        rest.y -= sunk;
        outRestPos.y -= sunk;
    }

    vec3 rel = rest;
    outFlow = vec2(0.0);
    if (inst.params.z < 0.5) {
        vec2 worldXZ = worldPlace(rest);
        float time = scene.cameraFrac.w;
        rel += plantSway(v, inst, worldXZ, plantWind(worldXZ, time), time);
        outFlow = windFlow(scene.viewProj, rest + plantSway(v, inst, worldXZ, plantWind(worldXZ, time - FLOW_STEP), time - FLOW_STEP), rel);
    }

    // parts and twigs take all from their tree
    bool attached = !FAR && (kind == KIND_PART || kind == KIND_TWIG);
    uint cardFirst = uint(inst.positionYaw.x);
    Attached there;

    // a card is either flat or open: outside of the picture then
    bool hidden = false;
    float host = inst.params.w, turned = inst.positionYaw.w;
    if (attached) {
        VegetationInstance tree = instances[uint(inst.params.w)];

        // no moss on what has its own colours: fungi and nests are of this year
        host = kind == KIND_PART && inst.foot.x == 0.0 ? 0.0 : tree.params.w;
        turned = tree.positionYaw.w;
        if (kind == KIND_TWIG) {
            float nearness = cardNearness(tree, cardFirst);
            hidden = nearness >= 1.0;
            there = openTwig(v, tree, cardFirst, nearness);
        } else {
            there = attachPart(v, inst, tree);
        }
        rest = there.rest;
        outRestPos = there.shadow;
        rel = there.now;
        outFlow = windFlow(scene.viewProj, there.before, there.now);
    } else if (!FAR && kind == KIND_PLANT && (v.packed >> 30) == 1u && fract(inst.params.w) > 0.0) {
        uint bits = (v.packed >> 26) & 15u;
        hidden = bits < 12u && cardNearness(inst, uint(gl_VertexIndex) - (bits & 3u)) < 1.0;
    }

    outRelPos = rel;
    outNormal = rotation * normalize(unpackVegetationNormal(v.packed) / stretch);
    if (lying) {
        groundSlope += grownSlope;
        vec2 outward = from / max(length(from), 1e-3);
        outNormal.xz += (1.0 / squeezed - 1.0) * dot(outNormal.xz, outward) * outward;
        outNormal = normalize(outNormal * vec3(grown, 1.0, grown) - vec3(groundSlope.x, 0.0, groundSlope.y) * outNormal.y);

        // a heap rises out of the ground without a crease: at its rim it is lit like that
        if (heap) outNormal = normalize(mix(normalize(vec3(-groundSlope.x, 1.0, -groundSlope.y)), outNormal, smoothstep(-0.05, 0.45, v.position.y)));
    }
    vec3 albedo = unpackVegetationAlbedo(v.packed);
    outMaterial = v.packed >> 30;
    outKind = 3u;
    outUv = vec2(outMaterial == 1u ? 0.0 : 100.0, 0.0);
    if (outMaterial == 1u) {
        // leaves: the 4 blue bits hold the card corner (0-1) and variant (2-3); blue follows green
        uint bits = (v.packed >> 26) & 15u;
        outKind = bits >> 2;
        uint corner = bits & 3u;
        outUv = vec2(corner == 1u || corner == 2u ? 1.0 : 0.0, corner >= 2u ? 1.0 : 0.0);
        albedo.b = leafBlue(albedo);

        // pink: blossom (leaves under snow have as much blue as green)
        if (outKind < 3u && albedo.b > 1.1 * albedo.g) {
            outKind |= LEAF_BLOSSOM;
            outUv = blossomUv(outUv, uint(gl_VertexIndex) - corner);
        }
    }
    if ((kind != KIND_PLANT && kind != KIND_MUSHROOM && kind < KIND_TIMBER) || kind == KIND_GROUND) outKind |= 4u;
    if (kind >= KIND_WET_ROCK && kind <= KIND_TIMBER) outKind |= 16u;
    if (kind == KIND_ICE) outKind |= 64u;
    if (kind == KIND_CRYSTAL) outKind |= 128u;
    if (kind == KIND_DRY_ROCK) outKind |= 256u;
    outKind |= (uint(inst.params.y / 4.0) & 63u) << 9;

    uint shape = (uint(inst.params.y / 4.0) >> 6) & 7u;
    if (kind == KIND_PLANT || kind == KIND_ROOT || attached) outKind |= shape << LEAF_SHAPE_SHIFT | (uint(host) & 15u) << MOSS_SHIFT;

    // of a twig: place on its card from the base to the tip
    float along = v.position.y;
    if (attached) {
        outNormal = there.normal;
        v.position.y = there.height;
    }
    if (kind == KIND_TWIG) {
        // the leaves of a card one by one, in its colour; the shoots as brown as on the card, which is tinted like its leaves
        vec3 low = unpackVegetationAlbedo(vertices[cardFirst].packed), high = unpackVegetationAlbedo(vertices[cardFirst + 2u].packed);
        bool shoot = outMaterial == 0u;
        albedo = mix(low, high, along);
        albedo.b = leafBlue(albedo);
        vec2 tone = sqrt(vec2(uvec2(v.packed >> 16, v.packed >> 21) & 31u) * (2.0 / 31.0));

        // the opened twig shows the bark itself
        albedo = shoot ? mix(albedo * vec3(1.03, 0.80, 1.18), vec3(0.36, 0.30, 0.24), smoothstep(0.0, 0.4, there.open)) : albedo * tone.xyy;
        outMaterial = 1u;
        outUv = vec2(uvec2(v.packed, v.packed >> 8) & 255u) / 256.0;
        outKind = (outKind & ~(3u | LEAF_BLOSSOM)) | (shoot ? 3u : LEAF_SINGLE);
    } else if (kind == KIND_PART && outMaterial == 1u) {
        uint corner = (v.packed >> 26) & 3u;

        // its place on the tree, which does not depend on the order of the instances
        uint own = floatBitsToUint(inst.positionYaw.y) ^ floatBitsToUint(inst.positionYaw.w);
        outUv = atlasUv(shape, leafCell(uint(gl_VertexIndex) - corner + own * 7u), outUv);
        outKind |= LEAF_SINGLE;
    } else if (kind == KIND_PART && inst.foot.x > 0.0) {
        albedo *= sqrt(inst.foot.xyz);

        // which way the trunk beside it looks here
        outUv = vec2(TRUNK_BESIDE, turned + inst.positionYaw.w);
    }

    // no two trees have quite the same green
    if (outMaterial == 1u && (kind == KIND_PLANT || kind == KIND_TWIG) && albedo.r < 0.95 * albedo.g) {
        albedo.r *= 1.0 + 0.09 * (fract(turned * 7.13) - 0.5);
    }

    if (cushion) {
        // lit like the needles around it, on a stone or a log like a heap of snow on the ground
        bool solid = inst.params.y >= 4.0;
        outMaterial = solid ? 0u : 1u;
        outKind = solid ? SNOW_BANK : SNOW_CUSHION;
        outUv = vec2(101.0, float(v.packed >> 21 & 31u) / 31.0 * SNOW_THICKEST * inst.params.x);
    } else {
        outKind |= (inst.snow >> 1 & 63u) << 23 | (inst.snow >> 7 & 1u) << 29;

        // an animal may shade it
        outKind |= (attached ? instances[uint(inst.params.w)].snow : inst.snow) & 1u << 31;
    }

    // the soil at the foot; a mound is of the ground around it, the brightness of its vertices is 0.5 where it is plain
    if (kind == KIND_GROUND) outKind |= 1u << 30;
    if (kind == KIND_GROUND && lying) {
        uint soil = uint(inst.foot.w), below = uint(inst.params.y / 4.0) >> 6;

        // what covers a mound is mixed in by the shading: it has the colour of the ground beneath, and that MAT_* + 1
        if (outMaterial == 0u && below != 0u) {
            outKind |= below << 15;
            outUv.x = 100.0 + 2.0 * albedo.g * albedo.g;

            // how much of the ground is covered around it: by snow (that is in the instance), by leaves where trees stand
            float trees = mix(TREE_COVER[soil & 63u], TREE_COVER[(soil >> 6) & 63u], float((soil >> 12) & 63u) / 63.0);
            outKind |= (inst.snow & 255u) == 0u ? uint(63.0 * trees + 0.5) << 23 : 1u << 21;
        }

        // leaves: the shading takes LEAF_REFLECTANCE off again; blades have the corner 1
        vec3 there = outMaterial == 1u ? leafLitterColor(soil, ((v.packed >> 26) & 3u) == 1u, fract(albedo.g * 31.0 * 0.618)) / LEAF_REFLECTANCE : soilColor(soil, below == 0u ? 0u : below - 1u, rest + cameraWorld(scene), length(base));
        albedo = sqrt(there * 2.0) * albedo.g;
    } else if (outMaterial == 0u && !cushion) {
        // what is no leaf has no texture coordinates: m above the ground instead, and its colour (packSoil)
        if (outUv.x != TRUNK_BESIDE) outUv.x = foot;

        // one colour for a whole triangle: the longest reach from the lowest 1.4 m, where it is seen, to here (ground_tests.hpp)
        if (foot < SOIL_CARRIED) {
            uint soil = uint(inst.foot.w);
            outUv.y = packSoil(soilColor(soil, 0u, base + cameraWorld(scene), length(base)), float(soil >> 18) / 63.0);
        }
    }

    // per-instance tint (albedo is sqrt-stored); cushions: the place on the host (m), their lumps sway with it
    outAlbedo = cushion ? v.position * inst.params.x : albedo * sqrt(mod(inst.params.y, 4.0));
    outHeight = v.position.y;

    // behind the far plane, all corners at one point
    gl_Position = hidden || fallen ? vec4(0.0, 0.0, -2.0, 1.0) : scene.viewProj * vec4(rel, 1.0);
}
