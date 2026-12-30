//
// Created by Claude Opus 5.6 on 2026-12-30.
//
// How much of the sun and of the sky a rough surface mirrors.

#ifndef REFLECTANCE_GLSL
#define REFLECTANCE_GLSL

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
