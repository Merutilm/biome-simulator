//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Vertices of what belongs to a tree but is drawn by itself: parts that grow on its trunk (KIND_PART, TrunkParts.hpp) and leaf
// cards that open into twigs near the eye (KIND_TWIG, TwigMesh.hpp). Both take the place and the sway of their tree.
// Included by vegetation.vert behind its buffers and plantSway.

#ifndef TREE_DETAILS_GLSL
#define TREE_DETAILS_GLSL

// LIANA_LENGTH (TrunkParts.hpp)
const float LIANA_LENGTH = 8.0;

/** A vertex of a part or a twig, relative to the camera. */
struct Attached {
    // without the wind, as drawn; on the thing that the TLAS holds there
    vec3 rest;
    vec3 shadow;

    // in the wind, now and FLOW_STEP ago
    vec3 now;
    vec3 before;
    vec3 normal;

    // m above the root of the tree, unscaled
    float height;

    // how far a twig has opened (0 .. 1)
    float open;
};

/** The corner of the place of a tree, relative to the camera. */
vec3 treeRoot(VegetationInstance tree) { return tree.positionYaw.xyz - scene.cameraFrac.xyz; }

/** Where the TLAS has a point of a tree: offset from its root as it is drawn without the wind. */
vec3 restPoint(VegetationInstance tree, vec3 offset) {
    float c = cos(tree.twist), s = sin(tree.twist);
    return treeRoot(tree) + vec3(c * offset.x + s * offset.z + tree.lean.x * offset.y, offset.y, c * offset.z - s * offset.x + tree.lean.y * offset.y);
}

/** Lengths of a leaf card between it and the eye, in the reach of its tree: from 1 on it stays flat. first: its first vertex. */
float cardNearness(VegetationInstance tree, uint first) {
    precise vec3 a = vertices[first].position, c = vertices[first + 2u].position, d = vertices[first + 3u].position;
    precise vec3 centre = treeRoot(tree) + yawRotation(tree.positionYaw.w) * (0.5 * (a + c) * tree.params.x);
    precise float nearness = length(centre) / (length(d - a) * tree.params.x * fract(tree.params.w) * 8.0);
    return nearness;
}

// ---------------- parts ----------------

/** The cell of the atlas that a single leaf of a part gets: most are sound. lot: any number. */
uint leafCell(uint lot) {
    uint h = (lot * 2654435769u) >> 28;
    return h < 11u ? h % 3u : h - 8u;
}

/** uv in the atlas (LeafTwig.cpp, leafAtlasUv) of a corner of a single leaf. */
vec2 atlasUv(uint shape, uint cell, vec2 corner) {
    uint number = (shape % 2u) * 8u + cell;
    return (vec2(number % 4u, number / 4u) + corner) * 0.25;
}

Attached attachPart(VegetationVertex v, VegetationInstance part, VegetationInstance tree) {
    // radius, slope and whether it hangs, in steps of 2^-20
    uint bits = uint(fract(part.params.z) * 1048576.0 + 0.5);
    float bent = float(bits & 1023u) / 1023.0;
    bool hangs = (bits & (1u << 18)) != 0u;
    float radius = hangs ? 0.0 : bent * 4.0;
    vec3 local = v.position * part.params.x;
    vec3 normal = unpackVegetationNormal(v.packed);
    if (radius > 0.0) {
        // around the trunk, whose radius changes on the way up
        float slope = float((bits >> 10) & 255u) / 127.5 - 1.5;
        float turn = local.x / radius, reach = radius + slope * local.y + local.z;
        float c = cos(turn), s = sin(turn);
        local = vec3(s * reach, local.y, c * reach);
        normal = normalize(vec3(c * normal.x + s * normal.z, normal.y - slope * normal.z, c * normal.z - s * normal.x));
    }
    float down = 0.0;
    if (hangs) {
        local.y = v.position.y * bent * 16.0 / LIANA_LENGTH;
        down = clamp(-v.position.y / LIANA_LENGTH, 0.0, 1.0);
    }
    vec3 place = part.positionYaw.xyz + yawRotation(part.positionYaw.w) * local;
    mat3 rotation = yawRotation(tree.positionYaw.w);
    vec3 offset = rotation * (place * tree.params.x);

    // it sways like the bark below it; what hangs from a limb hardly moves at its lower end
    VegetationVertex bark = VegetationVertex(radius > 0.0 ? vec3(place.xy, place.z) : part.positionYaw.xyz, 0u);
    float time = scene.cameraFrac.w, share = 1.0 - 0.8 * down * down;
    vec2 xz = worldPlace(treeRoot(tree) + rotation * (bark.position * tree.params.x));

    Attached a;
    a.rest = treeRoot(tree) + offset;
    a.shadow = restPoint(tree, offset);
    a.now = a.rest + share * plantSway(bark, tree, xz, plantWind(xz, time), time);
    a.before = a.rest + share * plantSway(bark, tree, xz, plantWind(xz, time - FLOW_STEP), time - FLOW_STEP);
    a.normal = rotation * (yawRotation(part.positionYaw.w) * normal);
    a.height = place.y;
    a.open = 1.0;
    return a;
}

// ---------------- twigs ----------------

/** Share of the four corners of a card in its point uv, along the two triangles it is drawn with; a little outside of it one is negative. */
vec4 cardShares(vec2 uv) {
    return uv.x >= uv.y ? vec4(1.0 - uv.x, uv.x - uv.y, uv.y, 0.0) : vec4(1.0 - uv.y, 0.0, uv.x, uv.y - uv.x);
}

/**
 * A vertex of a twig: on the card at the edge of the reach, nearer the leaves and shoots lift off it. Its place on the card stays,
 * so that nothing slides. nearness: cardNearness.
 */
Attached openTwig(VegetationVertex v, VegetationInstance tree, uint first, float nearness) {
    mat3 rotation = yawRotation(tree.positionYaw.w);
    float scale = tree.params.x, time = scene.cameraFrac.w;
    vec4 shares = cardShares(v.position.xy);
    vec3 corners[4] = vec3[4](vertices[first].position, vertices[first + 1u].position, vertices[first + 2u].position, vertices[first + 3u].position);
    vec3 shading = unpackVegetationNormal(vertices[first].packed);

    // the wind of the middle for the whole card
    vec2 xz = worldPlace(treeRoot(tree) + rotation * (0.5 * (corners[0] + corners[2]) * scale));
    vec2 wind = vec2(plantWind(xz, time), plantWind(xz, time - FLOW_STEP));
    uint packed = vertices[first].packed;
    Attached a;
    a.rest = a.shadow = a.now = a.before = vec3(0.0);
    a.height = 0.0;
    [[dont_unroll]] for (uint k = 0u; k < 4u; ++k) {
        if (shares[k] == 0.0) continue;
        VegetationVertex corner = VegetationVertex(corners[k], packed);
        vec3 offset = rotation * (corners[k] * scale), at = treeRoot(tree) + offset;
        vec2 own = worldPlace(at);
        a.rest += shares[k] * at;
        a.shadow += shares[k] * restPoint(tree, offset);
        a.now += shares[k] * (at + plantSway(corner, tree, own, wind.x, time));
        a.before += shares[k] * (at + plantSway(corner, tree, own, wind.y, time - FLOW_STEP));
        a.height += shares[k] * corners[k].y;
    }

    // up is the side that the crown turns outward
    vec3 u = corners[1] - corners[0], w = corners[3] - corners[0];
    float size = length(w) * scale;
    vec3 up = normalize(cross(u, w));
    if (dot(up, shading) < 0.0) up = -up;

    uint heights = uint(v.position.z);
    float open = 1.0 - smoothstep(0.55, 1.0, nearness);
    a.open = open;
    float lift = (float((heights >> 6) & 1023u) / 1023.0 * 2.0 - 1.0) * 0.4;
    float bend = float(heights & 63u) / 63.0 * 0.02;

    // the leaves of LOD 0 become bent before the finer mesh takes over (VegetationLibrary::TWIG_LOD0_REACH)
    float close = nearness * fract(tree.params.w) * 8.0;
    lift += bend * (1.0 - smoothstep(1.0, 1.45, close));
    vec3 raised = rotation * up * (size * (float(heights >> 16) * 0.00015 + open * lift));
    a.rest += raised;
    a.now += raised;
    a.before += raised;

    // every leaf catches the light in its own way
    float turn = float((v.packed >> 26) & 15u) / 16.0 * 6.2831853;
    a.normal = rotation * normalize(shading + 0.45 * open * (cos(turn) * normalize(u) + sin(turn) * normalize(w)));
    return a;
}

#endif
