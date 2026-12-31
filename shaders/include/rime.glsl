//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// Dew and frost of clear nights. They follow from the hour, the climate and the weather alone, nothing is stored: grass, ground
// and far land agree by themselves. Mirror of src/terrain/Rime.hpp.

#ifndef RIME_GLSL
#define RIME_GLSL

/** 0 .. 1, how much has fallen in this night: from the evening on, dried after the sun has risen. sun: unit vector toward it */
float rimeFall(vec3 sun) {
    // by day
    if (sun.y > 0.6) return 0.0;

    // the way back from BiomeSimApp::sunDirection, 12 .. 36 h
    float hour = 6.0 + atan(sun.y / 0.85, sun.x) * (12.0 / 3.14159265);
    if (hour < 12.0) hour += 24.0;
    return smoothstep(19.5, 28.0, hour) * (1.0 - smoothstep(30.7, 32.8, hour));
}

/** 0 .. 1, whether clouds keep the ground warm. storm: stormLevel */
float rimeClouds(float storm) { return smoothstep(0.15, 0.5, storm); }

/** x: dew, y: frost, 0 .. 1 each. temperature: BiomeSample, moisture: its humidity, less under trees; cloudy: rimeClouds */
vec2 rimeAt(float temperature, float moisture, float fall, float cloudy) {
    // in dry air it cools down more
    float night = temperature - mix(9.0, 5.0, moisture) * (1.0 - 0.8 * cloudy);
    float frozen = 1.0 - smoothstep(-1.5, 1.0, night);
    return fall * (1.0 - cloudy) * vec2(smoothstep(0.30, 0.55, moisture) * (1.0 - frozen), smoothstep(0.12, 0.35, moisture) * frozen);
}

#endif
