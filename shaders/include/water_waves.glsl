//
// Created by Claude Opus 5.5 on 2026-12-22.
//
// Gerstner wave sum shared by water.vert (displacement, normal). Wind-driven sea states come with the weather (M7).

#ifndef WATER_WAVES_GLSL
#define WATER_WAVES_GLSL

const int WAVE_COUNT = 5;
// xy: direction (normalised in code), z: wavelength (m), w: amplitude (m)
const vec4 WAVES[WAVE_COUNT] = vec4[](vec4(1.0, 0.35, 23.0, 0.26), vec4(0.7, -0.6, 13.0, 0.15),
                                      vec4(-0.25, 1.0, 8.5, 0.09), vec4(0.9, 0.9, 5.3, 0.05),
                                      vec4(-0.8, 0.4, 3.1, 0.025));
const float WAVE_STEEPNESS = 0.55; // Q in [0, 1]: crest sharpness (shared by all waves, divided by their count)

// xz: horizontal sea-level position, t: time (s), amplitudeScale: distance fade.
// Returns the displacement; normal receives the surface normal.
vec3 gerstner(vec2 xz, float t, float amplitudeScale, out vec3 normal) {
    vec3 offset = vec3(0.0);
    vec3 n = vec3(0.0, 1.0, 0.0);
    for (int i = 0; i < WAVE_COUNT; ++i) {
        vec2 d = normalize(WAVES[i].xy);
        float k = 6.2831853 / WAVES[i].z;
        float a = WAVES[i].w * amplitudeScale;
        float omega = sqrt(9.81 * k); // deep water dispersion
        // steepness from the unfaded amplitude: the horizontal motion fades together with the height
        float q = WAVE_STEEPNESS / (k * WAVES[i].w * float(WAVE_COUNT));
        float theta = k * dot(d, xz) - omega * t + float(i) * 1.7;
        float c = cos(theta), s = sin(theta);
        offset += vec3(q * a * d.x * c, a * s, q * a * d.y * c);
        n -= vec3(d.x * k * a * c, q * k * a * s, d.y * k * a * c);
    }
    normal = normalize(n);
    return offset;
}

#endif
