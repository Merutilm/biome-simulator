//
// Created by Claude Opus 5.5 on 2026-12-23.
// Modified by Claude Opus 5.6 on 2026-12-27.
// Modified by Claude Opus 5.6 on 2026-12-28.
//
// Surface materials: two 2D texture arrays (procedurally baked, src/render/MaterialBake.cpp; same layout as scanned
// PBR sets so they can be swapped in):
//   matAlbedo  rgb albedo (sRGB), a height (ground / rock / bark) or coverage (leaf cards)
//   matSurface rg tangent normal xy, b roughness, a cavity AO
// Includers define MAT_BINDING (set 0: albedo at MAT_BINDING, surface at MAT_BINDING + 1).
//
// Terrain uses triplanar projection with stochastic tiling (random per-cell offsets on a triangle grid blended by
// barycentric weights; Heitz & Neyret 2018, simplified to a right-triangle grid so the cell lattice stays aligned
// with the 64 m chunk grid: texture coordinates are camera-chunk relative and every tile size divides 64 m), and
// height-based blending between layers. Shading: GGX specular (Smith height-correlated visibility, Schlick Fresnel).

#ifndef MATERIALS_GLSL
#define MATERIALS_GLSL

layout (set = 0, binding = MAT_BINDING) uniform sampler2DArray matAlbedo;
layout (set = 0, binding = MAT_BINDING + 1) uniform sampler2DArray matSurface;

const int MAT_ROCK = 0;
const int MAT_SOIL = 1;
const int MAT_GRASS_GROUND = 2;
const int MAT_SAND = 3;
const int MAT_SNOW = 4;
const int MAT_LITTER = 5;
const int MAT_BARK = 6;
const int MAT_LEAF_BROAD = 7;
const int MAT_LEAF_SMALL = 8;
const int MAT_NEEDLES = 9;
const int MAT_SALT = 10;
const int MAT_LAVA_ROCK = 11;
const int MAT_MOSS = 12;
const int MAT_GRAVEL = 13;
const int MAT_CRACKED = 14;

// tiles per 64 m chunk (tile size = 64 / value; integer so chunk shifts move whole tiles)
float materialTilesPerChunk(int layer) {
    switch (layer) {
        case MAT_ROCK: return 12.0;   // 5.33 m
        case MAT_SOIL: return 32.0;   // 2 m
        case MAT_GRASS_GROUND: return 32.0;
        case MAT_SAND: return 20.0;   // 3.2 m
        case MAT_SNOW: return 16.0;   // 4 m
        case MAT_LITTER: return 40.0; // 1.6 m
        case MAT_SALT: return 20.0;
        case MAT_LAVA_ROCK: return 16.0;
        case MAT_CRACKED: return 24.0;
        default: return 32.0;
    }
}

// how much the texture normals are exaggerated (1: as baked)
float materialRelief(int layer) {
    switch (layer) {
        case MAT_ROCK: return 1.8;
        case MAT_SAND: return 1.2;
        case MAT_SNOW: return 1.4;
        default: return 1.6;
    }
}

uvec2 materialHash(ivec2 c) {
    uvec2 q = uvec2(c) * uvec2(1597334673u, 3812015801u);
    uint n = (q.x ^ q.y) * 1597334673u;
    return uvec2(n, n * 3812015801u ^ (n >> 16));
}

vec3 materialMean(int layer) {
    return textureLod(matAlbedo, vec3(0.5, 0.5, float(layer)), 16.0).rgb;
}

struct MatTap {
    vec4 albedoHeight;
    vec4 surface;
};

MatTap materialTap(vec2 uv, int layer, vec2 du, vec2 dv) {
    MatTap t;
    t.albedoHeight = textureGrad(matAlbedo, vec3(uv, float(layer)), du, dv);
    t.surface = textureGrad(matSurface, vec3(uv, float(layer)), du, dv);
    return t;
}

/**
 * Stochastic tap: uv in tiles, cellBase = integer tile offset of the camera chunk (keeps the random cells fixed in the
 * world when the camera crosses chunks). 3 taps, barycentric weights sharpened by height.
 */
MatTap materialStochastic(vec2 uv, ivec2 tileBase, int layer, vec2 du, vec2 dv) {
    const float CELLS = 2.0; // cells per tile
    vec2 g = uv * CELLS;
    ivec2 base = ivec2(floor(g));
    vec2 f = g - vec2(base);
    // right-triangle grid: lower or upper triangle of the cell
    bool upper = f.x + f.y > 1.0;
    ivec2 v1 = upper ? base + ivec2(1, 1) : base;
    ivec2 v2 = base + ivec2(1, 0);
    ivec2 v3 = base + ivec2(0, 1);
    vec3 w = upper ? vec3(f.x + f.y - 1.0, 1.0 - f.y, 1.0 - f.x) : vec3(1.0 - f.x - f.y, f.x, f.y);
    ivec2 cellBase = tileBase * int(CELLS);
    MatTap t1 = materialTap(uv + vec2(materialHash(v1 + cellBase) & 0xFFFFu) / 65536.0, layer, du, dv);
    MatTap t2 = materialTap(uv + vec2(materialHash(v2 + cellBase) & 0xFFFFu) / 65536.0, layer, du, dv);
    MatTap t3 = materialTap(uv + vec2(materialHash(v3 + cellBase) & 0xFFFFu) / 65536.0, layer, du, dv);
    // height-aware sharpening hides the blend zones (taller features win)
    w = pow(w, vec3(3.0)) * (vec3(t1.albedoHeight.a, t2.albedoHeight.a, t3.albedoHeight.a) + 0.25);
    w /= max(w.x + w.y + w.z, 1e-5);
    MatTap r;
    r.albedoHeight = t1.albedoHeight * w.x + t2.albedoHeight * w.y + t3.albedoHeight * w.z;
    r.surface = t1.surface * w.x + t2.surface * w.y + t3.surface * w.z;
    return r;
}

struct Surface {
    vec3 albedo;
    vec3 normal;
    float roughness;
    float ao;
};

/**
 * Up to four ground layers blended by weight and height. pos: chunk-relative position (cameraFrac + relPos, m);
 * dpdx / dpdy: its screen derivatives (zero for secondary rays: then the coarsest useful mip via `footprint`);
 * chunk: camera chunk; tints: rgb, w = 1 tint relative to the layer's mean colour, 0 multiply raw texture.
 * detail: 0..1 (fades textures out with distance; 0 returns the tinted means and the geometric normal).
 */
Surface triplanarMaterials(vec3 pos, vec3 n, vec3 dpdx, vec3 dpdy, ivec3 chunk, ivec4 layers, vec4 weights,
                           vec4 tints[4], float detail, bool stochastic) {
    Surface s;
    s.albedo = vec3(0.0);
    s.roughness = 0.0;
    s.ao = 0.0;
    float wsum = dot(weights, vec4(1.0));
    weights /= max(wsum, 1e-5);
    if (detail <= 0.0) {
        for (int l = 0; l < 4; ++l) {
            if (weights[l] <= 0.0) continue;
            vec3 mean = materialMean(layers[l]);
            s.albedo += weights[l] * (tints[l].w > 0.5 ? tints[l].rgb : mean * tints[l].rgb);
            s.roughness += weights[l] * 0.85;
        }
        s.normal = n;
        s.ao = 1.0;
        return s;
    }
    vec3 bw = pow(abs(n), vec3(4.0));
    bw /= bw.x + bw.y + bw.z;
    bw = max(bw - 0.03, 0.0);
    bw /= bw.x + bw.y + bw.z;

    // within a few metres the texels are bigger than the pixels: the same texture once more, DETAIL_SCALE times finer
    const float DETAIL_SCALE = 5.0;
    float footprint = min(length(dpdx), length(dpdy));
    float closeUp = footprint > 0.0 ? detail * (1.0 - smoothstep(0.003, 0.012, footprint)) : 0.0;

    vec3 albedo[4];
    float height[4];
    vec4 surf[4];
    vec2 tnX[4], tnY[4], tnZ[4];
    for (int l = 0; l < 4; ++l) {
        albedo[l] = vec3(0.0);
        height[l] = 0.0;
        surf[l] = vec4(0.0);
        tnX[l] = tnY[l] = tnZ[l] = vec2(0.0);
        if (weights[l] <= 0.0) continue;
        int layer = layers[l];
        float tiles = materialTilesPerChunk(layer);
        float inv = tiles / 64.0;
        float relief = materialRelief(layer);
        ivec3 tileBase = chunk * int(tiles);
        for (int a = 0; a < 3; ++a) {
            if (bw[a] <= 0.0) continue;
            vec2 uv = a == 0 ? pos.zy : (a == 1 ? pos.xz : pos.xy);
            vec2 du = (a == 0 ? dpdx.zy : (a == 1 ? dpdx.xz : dpdx.xy)) * inv;
            vec2 dv = (a == 0 ? dpdy.zy : (a == 1 ? dpdy.xz : dpdy.xy)) * inv;
            ivec2 tb = a == 0 ? tileBase.zy : (a == 1 ? tileBase.xz : tileBase.xy);
            MatTap t = stochastic ? materialStochastic(uv * inv, tb, layer, du, dv) : materialTap(uv * inv, layer, du, dv);
            if (closeUp * bw[a] > 0.1) {
                MatTap fine = materialTap(uv * inv * DETAIL_SCALE, layer, du * DETAIL_SCALE, dv * DETAIL_SCALE);
                vec3 grain = fine.albedoHeight.rgb / max(materialMean(layer), vec3(0.02));
                t.albedoHeight.rgb *= mix(vec3(1.0), grain, 0.7 * closeUp);
                t.albedoHeight.a += 0.3 * closeUp * (fine.albedoHeight.a - 0.5);
                t.surface.xy += 0.5 * closeUp * (fine.surface.xy - 0.5);
                t.surface.a *= mix(1.0, fine.surface.a, closeUp);
            }
            albedo[l] += bw[a] * t.albedoHeight.rgb;
            height[l] += bw[a] * t.albedoHeight.a;
            surf[l] += bw[a] * t.surface;
            vec2 tn = (t.surface.xy * 2.0 - 1.0) * relief;
            if (a == 0) tnX[l] = tn; else if (a == 1) tnY[l] = tn; else tnZ[l] = tn;
        }
        vec3 mean = materialMean(layer);
        albedo[l] = tints[l].w > 0.5 ? tints[l].rgb * albedo[l] / max(mean, vec3(0.02)) : albedo[l] * tints[l].rgb;
    }
    // height blend (blend depth 0.2): heights add to the weights, the highest layers win
    float top = -1e9;
    for (int l = 0; l < 4; ++l) if (weights[l] > 0.0) top = max(top, height[l] + weights[l]);
    vec4 b = vec4(0.0);
    for (int l = 0; l < 4; ++l) if (weights[l] > 0.0) b[l] = max(height[l] + weights[l] - (top - 0.2), 0.0);
    b /= max(dot(b, vec4(1.0)), 1e-5);
    vec2 bx = vec2(0.0), by = vec2(0.0), bz = vec2(0.0);
    for (int l = 0; l < 4; ++l) {
        s.albedo += b[l] * albedo[l];
        s.roughness += b[l] * surf[l].b;
        s.ao += b[l] * surf[l].a;
        bx += b[l] * tnX[l];
        by += b[l] * tnY[l];
        bz += b[l] * tnZ[l];
    }
    // whiteout blend per projection (Golus 2017), fading toward the geometric normal with distance
    bx *= detail;
    by *= detail;
    bz *= detail;
    vec3 nx = vec3(bx + n.zy, abs(n.x));
    vec3 ny = vec3(by + n.xz, abs(n.y));
    vec3 nz = vec3(bz + n.xy, abs(n.z));
    nx.z *= sign(n.x);
    ny.z *= sign(n.y);
    nz.z *= sign(n.z);
    s.normal = normalize(nx.zyx * bw.x + ny.xzy * bw.y + nz.xyz * bw.z);
    s.ao = mix(1.0, s.ao, detail);
    return s;
}

// ---------------- BRDF ----------------

/**
 * Diffuse light of a rough surface, in place of n.l (Oren-Nayar in the form of Fujii 2012): rock and soil lit from
 * where one looks hardly darken toward their rims, unlike smooth plastic.
 */
float roughDiffuse(vec3 n, vec3 v, vec3 l) {
    const float SIGMA = 0.3;
    const float A = 1.0 / (1.0 + (0.5 - 2.0 / (3.0 * 3.14159265)) * SIGMA);
    float ndl = max(dot(n, l), 0.0);
    float ndv = max(dot(n, v), 0.0);
    float s = dot(l, v) - ndl * ndv;

    // at least 0.6: the light has to fade out where the surface turns away
    return ndl * A * (1.0 + SIGMA * s / (s > 0.0 ? max(max(ndl, ndv), 0.6) : 1.0));
}

/** Shading normal that faces the eye again where the relief has turned it away (such a flank could not be seen). */
vec3 visibleNormal(vec3 n, vec3 v) {
    float away = dot(n, v) - 0.08;
    return away < 0.0 ? normalize(n - away * v) : n;
}

/** GGX specular times n.l, in the scene's light units (Lambert diffuse = albedo * E, i.e. includes pi). f90: at grazing angles. */
vec3 ggxSpecular(vec3 n, vec3 v, vec3 l, float roughness, vec3 f0, float f90) {
    vec3 h = normalize(v + l);
    float ndl = max(dot(n, l), 0.0);
    float ndv = max(dot(n, v), 1e-4);
    float ndh = max(dot(n, h), 0.0);
    float a = max(roughness * roughness, 0.002);
    float a2 = a * a;
    float d = a2 / (3.14159265 * pow(ndh * ndh * (a2 - 1.0) + 1.0, 2.0));
    float gv = ndl * sqrt(ndv * ndv * (1.0 - a2) + a2);
    float gl = ndv * sqrt(ndl * ndl * (1.0 - a2) + a2);
    float vis = 0.5 / max(gv + gl, 1e-5);
    vec3 f = f0 + (f90 - f0) * pow(1.0 - max(dot(v, h), 0.0), 5.0);
    return 3.14159265 * d * vis * f * ndl;
}

vec3 ggxSpecular(vec3 n, vec3 v, vec3 l, float roughness, vec3 f0) { return ggxSpecular(n, v, l, roughness, f0, 1.0); }

/** f90 of dry ground: its grains stand in each other's way at grazing angles, only smooth or wet faces become mirrors there. */
float grazingReflectance(float roughness) { return mix(1.0, 0.15, smoothstep(0.5, 0.85, roughness)); }

/** Split-sum environment BRDF approximation (Karis 2014, mobile). */
vec3 envBrdfApprox(vec3 f0, float roughness, float ndv) {
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * ndv)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

#endif
