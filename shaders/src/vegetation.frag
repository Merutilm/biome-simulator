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

layout (location = 0) in vec3 inRelPos;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec3 inAlbedo;
layout (location = 3) flat in uint inMaterial;
layout (location = 4) in float inHeight;
layout (location = 5) in vec2 inUv;
layout (location = 6) flat in uint inKind;
layout (location = 7) in vec3 inRestPos;
layout (location = 0) out vec4 outColor;

layout (early_fragment_tests) in; // the depth pass (leaf_depth.frag) already cut the leaf shapes out

const uint MATERIAL_BARK = 0u;
const uint MATERIAL_LEAF = 1u;
const uint MATERIAL_GLOW = 2u;
const uint MATERIAL_FLESH = 3u; // mushroom: smooth fibrous flesh, glow keyed from the interpolated colour

// the leaf colours of the species name a hue: a leaf reflects some 5, 10 and 3 % of red, green and blue light. Petals
// and snow stay brighter. The crowns then match canopyColor (climate.glsl) of the forests further away
const vec3 LEAF_REFLECTANCE = vec3(0.49, 0.49, 0.50);
const vec3 BLOSSOM_REFLECTANCE = vec3(0.72);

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

void main() {
    vec3 n = normalize(inNormal);
    vec3 geomN = n;
    bool leaf = inMaterial == MATERIAL_LEAF;
    bool grass = (inKind & 8u) != 0u;
    bool rock = (inKind & 4u) != 0u;
    bool inCave = (inKind & 16u) != 0u; // stands or hangs in a cave: no sky light
    bool ice = (inKind & 64u) != 0u;
    bool crystal = (inKind & 128u) != 0u;
    bool dry = (inKind & 256u) != 0u;
    float underground = inCave ? 1.0 : 0.0;
    uint card = inKind & 3u;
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
    float blossom = leaf && !grass ? smoothstep(0.75, 1.0, inAlbedo.b / max(inAlbedo.g, 0.02)) : 0.0;
    if (leaf && !grass && !inCave) albedo *= mix(LEAF_REFLECTANCE, BLOSSOM_REFLECTANCE, blossom);

    // not the seagrass, which is dark already
    if (leaf && grass && pw.y > SEA_LEVEL) albedo = grassReflectance(albedo);
    if (leaf && card < 3u) {
        int layer = MAT_LEAF_BROAD + int(card);
        leafTex = texture(matAlbedo, vec3(inUv, float(layer)));
        vec4 surf = texture(matSurface, vec3(inUv, float(layer)));
        n = perturbNormal(n, inRelPos, inUv, vec3(surf.xy * 2.0 - 1.0, 1.0) * vec3(0.8, 0.8, 1.0));
        vec3 detail = leafTex.rgb / max(materialMean(layer), vec3(0.02));
        albedo *= mix(detail, vec3(dot(detail, vec3(0.2126, 0.7152, 0.0722))), blossom);
        roughness = surf.b;
        cavity = surf.a;
    }
    if (leaf && grass && near > 0.0) { // blades are folded along a pale midrib, the leaflets of a fern have one each
        bool fern = (inKind & 32u) != 0u;
        float across = abs(inUv.x);
        float leaflet = fract(inUv.y * 13.0 - across * 1.3 + (inUv.x < 0.0 ? 0.5 : 0.0)) - 0.5; // see grass_depth.frag
        vec3 fold = fern ? vec3(0.0, -leaflet * 1.4, 1.0) : vec3(-0.55 * inUv.x, 0.0, 1.0);
        n = normalize(mix(n, perturbNormal(n, inRelPos, inUv, fold), near));
        float rib = 1.0 - smoothstep(0.05, 0.18, fern ? min(across, abs(leaflet)) : across);
        albedo *= 1.0 + near * (0.35 * rib - 0.12);
    }
    // procedural world-space variation (trees are static)
    if (crystal) {
        // clear, with the light deep inside: the edges and the tips are brighter
        albedo = mix(vec3(0.30), crystalColor(pw), 0.6) * (0.8 + 0.2 * inAlbedo.r);
        roughness = 0.12;
    } else if (inMaterial == MATERIAL_BARK && rock) {
        // the few bits of the vertex colour turn dark greys yellow or violet: brightness only
        bool basalt = dry && inAlbedo.g < 0.36;
        if (basalt) albedo = inAlbedo.g * inAlbedo.g * vec3(1.0, 0.98, 1.0);

        // boulders: triplanar rock layer tinted by the vertex colour
        vec4 tints[4] = vec4[4](vec4(albedo, 1.0), vec4(0.0), vec4(0.0), vec4(0.0));
        Surface srf = triplanarMaterials(chunkPos, n, dFdx(inRelPos), dFdy(inRelPos), scene.cameraChunk.xyz,
                                         ivec4(MAT_ROCK, 0, 0, 0), vec4(1, 0, 0, 0), tints, texDetail, false);
        albedo = srf.albedo;
        n = srf.normal;
        roughness = srf.roughness;
        cavity = srf.ao;
        if (!inCave || dry) n = surfaceRelief(chunkPos, scene.cameraChunk.xyz, n, basalt ? 0.18 : 0.45, 1.0, distance, cavity);
        if (basalt) {
            n = vesicles(chunkPos, scene.cameraChunk.xyz, n, 1.0, distance, albedo, cavity);
            roughness = 0.70;
        }
        if (inCave && !dry) {
            // ice is smoother than the rock
            vec3 rough = caveRoughness(chunkPos, scene.cameraChunk.xyz, n, distance, cavity);
            n = ice ? normalize(mix(n, rough, 0.25)) : rough;
            // water runs over all of them: never quite dry
            caveSurface(pw, geomN, max(caveWetness(pw, uint(scene.cameraChunk.w)), 0.5), albedo, n, roughness);
            if (ice) roughness = 0.14;
            else albedo *= flowstone(pw);
        }
        // none on ice
        float moss = inCave || inAlbedo.b > 0.8 ? 0.0 : smoothstep(0.55, 0.9, n.y) * smoothstep(-0.1, 0.4, gradientNoise(pw * 0.6, 208u));
        albedo = mix(albedo, vec3(0.10, 0.16, 0.05), moss * 0.7);
    } else if (inMaterial == MATERIAL_BARK) {
        if (abs(n.y) < 0.75 && texDetail > 0.0) {
            // bark texture, two vertical projections (u around the stem, v up): 0.5 m x 1.6 m tiles
            vec2 wxz = pow(abs(n.xz), vec2(4.0));
            wxz /= wxz.x + wxz.y + 1e-5;
            vec2 scale = vec2(128.0, 40.0) / 64.0;
            vec2 uvX = vec2(chunkPos.z, chunkPos.y) * scale;
            vec2 uvZ = vec2(chunkPos.x, chunkPos.y) * scale;
            vec4 ax = texture(matAlbedo, vec3(uvX, float(MAT_BARK)));
            vec4 az = texture(matAlbedo, vec3(uvZ, float(MAT_BARK)));
            vec4 sx = texture(matSurface, vec3(uvX, float(MAT_BARK)));
            vec4 sz = texture(matSurface, vec3(uvZ, float(MAT_BARK)));
            vec3 tex = ax.rgb * wxz.x + az.rgb * wxz.y;
            albedo *= mix(vec3(1.0), tex / max(materialMean(MAT_BARK), vec3(0.02)), texDetail);
            // the same bark again, 3.2 x wider and 4 x taller: deep furrows between the ridges of thick trunks
            vec2 coarse = vec2(40.0, 10.0) / 64.0;
            vec4 cx = texture(matSurface, vec3(vec2(chunkPos.z, chunkPos.y) * coarse, float(MAT_BARK)));
            vec4 cz = texture(matSurface, vec3(vec2(chunkPos.x, chunkPos.y) * coarse, float(MAT_BARK)));
            // whiteout onto the two vertical projections
            vec2 tx = ((sx.xy * 2.0 - 1.0) * 1.5 + (cx.xy * 2.0 - 1.0) * 1.3) * texDetail;
            vec2 tz = ((sz.xy * 2.0 - 1.0) * 1.5 + (cz.xy * 2.0 - 1.0) * 1.3) * texDetail;
            vec3 nx = vec3(tx + n.zy, abs(n.x) * sign(n.x));
            vec3 nz = vec3(tz + n.xy, abs(n.z) * sign(n.z));
            n = normalize(nx.zyx * wxz.x + nz.xyz * wxz.y);
            cavity = mix(1.0, sx.a * cx.a * wxz.x + sz.a * cz.a * wxz.y, texDetail);
            albedo *= mix(1.0, cavity, 0.5);
            roughness = 0.9;
        } else if (abs(n.y) >= 0.75) {
            // horizontal bark-material surfaces (mushroom caps, gill undersides): soft mottling
            albedo *= 0.85 + 0.3 * (gradientNoise(pw * 2.2, 203u) * 0.5 + 0.5);
        }
    } else if (inMaterial == MATERIAL_FLESH) {
        // flesh: fine fibres along the surface (soft, no fissures), gentle mottling
        float fibre = gradientNoise(vec3(pw.x * 14.0, pw.y * 1.2, pw.z * 14.0), 206u) * 0.5 + 0.5;
        float mottle = gradientNoise(pw * 1.1, 207u) * 0.5 + 0.5;
        albedo *= (0.93 + 0.12 * fibre) * (0.9 + 0.2 * mottle);
        roughness = 0.6;
    } else if (leaf) {
        // foliage: clump-scale hue / brightness variation (sun-bleached vs deep), fine speckle on untextured leaves
        float clump = gradientNoise(pw * 0.33, 204u) * 0.5 + 0.5;
        albedo *= mix(vec3(0.78, 0.86, 0.80), mix(vec3(1.18, 1.10, 0.85), vec3(1.12), blossom), clump);
        if (card == 3u) albedo *= 0.88 + 0.24 * (gradientNoise(pw * 5.0, 205u) * 0.5 + 0.5);
    }
    if (!inCave) {
        // a film of rain: darker, and the leaves shine
        float wet = rainAt(pw.xz).x;
        if (wet > 0.0) wet *= smoothstep(0.0, 1.0, surfaceAt(pw.xz).temperature - 0.0065 * max(pw.y, 0.0));
        albedo *= 1.0 - (leaf ? 0.15 : 0.3) * wet;
        roughness = mix(roughness, min(roughness, leaf ? 0.38 : 0.45), wet);
    }
    vec3 light = inMaterial == MATERIAL_GLOW ? MUSHROOM_GLOW : vec3(0.0);
    if (inMaterial == MATERIAL_FLESH) {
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
    float back = leaf ? max(-ndl, 0.0) : 0.0;
    if ((max(ndl, 0.0) > 0.0 || back > 0.0) && KEY_ON &&
        (cameraFlags(scene) & RENDER_NO_SHADOWS) == 0u) {
        // leaves: offset along the face toward the sun so the leaf itself does not occlude its translucency.
        // From the rest position: the TLAS holds the plants without wind, a ray from the swaying surface would start
        // in front of and behind its own leaves in turn (flickering self-shadows)
        visibility = sunVisibility(inRestPos, dot(geomN, sunDir) >= 0.0 ? geomN : -geomN, sunDir);
    } else if ((cameraFlags(scene) & RENDER_NO_SHADOWS) != 0u) {
        visibility = 1.0 - underground;
    }
    if (visibility > 0.0) visibility *= cloudShadow(p, sunDir);

    // the trees cast shadows up to 260 m (VegetationLibrary::TREE_SHADOW_DISTANCE), beyond the mean of what the leaves
    // of a crown and its neighbours take from each other
    if (leaf && !grass) visibility *= mix(1.0, 0.6, smoothstep(210.0, 290.0, distance));
    vec3 absorbed = grass ? waterAbsorption(SEA_LEVEL - p.y) : vec3(1.0); // seagrass
    if (grass && p.y < SEA_LEVEL) visibility *= caustics(p, SEA_LEVEL, sunDir, scene.cameraFrac.w, distance);
    vec3 sun = KEY_COLOR * visibility * absorbed;
    // translucency: thin leaves / blades pass warm-green light through
    vec3 direct = sun * (max(ndl, 0.0) + back * (grass ? 0.3 : 0.45) * mix(vec3(0.9, 1.1, 0.6), vec3(1.1, 0.8, 0.9), blossom) * (grass ? 1.0 : leafTex.a));
    vec3 v = -inRelPos / max(distance, 1e-3);
    vec3 spec = sun * ggxSpecular(n, v, sunDir, roughness, vec3(leaf ? 0.05 : 0.04)) * (grass ? 0.35 : 1.0);

    // ambient: probe GI (or sky), canopy self-occlusion inside crowns, contact AO on wood / rock
    float canopy = leaf && !grass ? mix(0.7, 1.0, smoothstep(0.0, 1.0, inHeight / 12.0)) : (grass ? mix(0.18, 1.0, smoothstep(0.0, 9.0, inHeight)) : inCave ? 1.0 : 0.8);
    vec3 sky = ambientIrradiance(inRelPos, n, geomN, underground) * canopy * cavity;
    // thin leaves also pass the light arriving on their back side (diffuse transmission of the sky / bounce)
    if (leaf && !grass) sky *= 1.0 + 0.35 * leafTex.a;
    float exposed = leaf || grass ? canopy : rtAmbientOcclusion(inRestPos, geomN, distance);
    if (!leaf && !grass) sky *= exposed;
    sky *= absorbed;
    vec3 ambient = sky;
    if (grass && p.y < SEA_LEVEL) {
        spec = vec3(0.0); // water on both sides of the wax: hardly any reflection
    } else if (leaf && distance < 120.0) { // the waxy side of the leaves mirrors the sky, as far as it is open here
        const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
        float open = min(dot(sky, LUMA) / max(dot(SKY_AMBIENT, LUMA), 1e-5), 1.0);
        spec += reflectedAmbient(inRelPos, reflect(-v, n), 0.0) * envBrdfApprox(vec3(0.04), roughness, max(abs(dot(n, v)), 1e-3)) *
                open * (grass ? 0.2 : 0.4) * (1.0 - smoothstep(80.0, 120.0, distance));
    }
    vec3 color = albedo * (direct + ambient) + spec + light;
    if (inCave && roughness < 0.6) {
        color += reflectedAmbient(inRelPos, reflect(-v, n), underground) *
                 envBrdfApprox(vec3(0.04), roughness, max(dot(n, v), 1e-3)) * cavity * (1.0 - smoothstep(0.35, 0.6, roughness));
    }
    color += headlampLight(inRelPos, inRestPos, n, geomN, v, albedo, roughness, vec3(leaf ? 0.05 : 0.04), underground * exposed);
    if ((cameraFlags(scene) & RENDER_DEBUG_GI) != 0u) color = vec3(0.5) * ambient;
    if (grass) color = submergedView(color, inRelPos, p, scene);
    outColor = vec4(sceneFog(color, inRelPos, scene), 1.0);
}
