//
// Created by Claude Opus 5.6 on 2026-12-31.
//
// The ground at the foot of plants and stones (VegetationInstance.foot). Requires density.glsl, climate.glsl and ground_pieces.glsl.

#ifndef GROUND_SOIL_GLSL
#define GROUND_SOIL_GLSL

// as in materials.glsl, which the vertex shader does not include
const uint SOIL_SNOW = 4u;
const uint SOIL_LITTER = 5u;

/** Colour of the ground at p (world). soil: VegetationInstance.foot.w, material: MAT_* that covers it */
vec3 soilColor(uint soil, uint material, vec3 p, float relDistance) {
    GroundNoise noise = groundNoise(p, relDistance);
    vec3 color = mix(biomeGround(soil & 63u, noise, relDistance), biomeGround((soil >> 6) & 63u, noise, relDistance), float((soil >> 12) & 63u) / 63.0);

    // both as in shadeTerrainEx
    if (material == SOIL_SNOW) return vec3(0.88, 0.90, 0.94);
    if (material == SOIL_LITTER) return mix(vec3(0.085, 0.060, 0.030), color, 0.45);
    return color;
}

/** Colour of what has fallen on the ground there, or of the grass that grows at the foot. lot: 0 .. 1 */
vec3 leafLitterColor(uint soil, bool blades, float lot) {
    uint biome = soil & 63u;
    if (blades) {
        bool dry = biome == BIOME_SAVANNA || biome == BIOME_TERRACE_STEPPE || biome == BIOME_MEDITERRANEAN || biome == BIOME_TUNDRA || biome == BIOME_HEATH;
        return grassReflectance(dry ? mix(vec3(0.60, 0.50, 0.24), vec3(0.42, 0.42, 0.16), lot) : mix(vec3(0.24, 0.42, 0.10), vec3(0.36, 0.46, 0.15), lot));
    }
    return fallenLeafColor(biome, lot);
}

#endif
