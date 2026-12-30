//
// Created by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <cstdint>

/**
 * Every text the player can read. The words stand in res/locale/<language>.ftl under the same name in lower case with
 * hyphens (TAB_TIME: tab-time). A new text: one name here, one line in each file.
 */
#define BIOME_SIM_TEXT_KEYS(X)                                                                                               \
    /* tabs and buttons of the options menu */                                                                               \
    X(TAB_TIME) X(TAB_WORLD) X(TAB_GRAPHICS) X(TAB_CONTROLS) X(TAB_TELEPORT) X(MENU_RESUME) X(MENU_QUIT)                     \
    /* values: a number and its unit */                                                                                      \
    X(VALUE_OFF) X(VALUE_PLAIN) X(VALUE_TIMES) X(VALUE_EV) X(VALUE_PERCENT) X(VALUE_METRES) X(VALUE_KILOMETRES)              \
    X(VALUE_METRES_PER_SECOND) X(VALUE_APERTURE) X(VALUE_SHUTTER)                                                            \
    /* time */                                                                                                               \
    X(PERIOD_DEEP_NIGHT) X(PERIOD_DAWN) X(PERIOD_MORNING) X(PERIOD_NOON) X(PERIOD_AFTERNOON) X(PERIOD_DUSK) X(PERIOD_NIGHT)  \
    X(TIME_RUNNING) X(TIME_SPEED) X(TIME_SPEED_HINT) X(SUN_RISE) X(SUN_NOON) X(SUN_SET) X(SUN_NIGHT) X(MOON_PHASE)           \
    X(MOON_HINT) X(MOON_NEW) X(MOON_WAXING_CRESCENT) X(MOON_FIRST_QUARTER) X(MOON_WAXING_GIBBOUS) X(MOON_FULL)               \
    X(MOON_WANING_GIBBOUS) X(MOON_LAST_QUARTER) X(MOON_WANING_CRESCENT)                                                      \
    /* world */                                                                                                              \
    X(WEATHER) X(WEATHER_CYCLE) X(WEATHER_NATURAL) X(WEATHER_STORM) X(WEATHER_FOG) X(WEATHER_HINT) X(WEATHER_NOW)            \
    X(WEATHER_NOW_VALUE) X(SKY_CLEAR) X(SKY_CLOUDY) X(SKY_RAIN) X(SKY_STORM) X(SEED) X(SEED_NOW) X(SEED_RANDOM)              \
    X(SEED_REGENERATE) X(SEED_HINT) X(POSITION) X(POSITION_VALUE) X(DEVELOPMENT) X(TREE_LINEUP) X(TREE_LINEUP_HINT)          \
    /* graphics */                                                                                                           \
    X(GRAPHICS_PICTURE) X(GRAPHICS_LIGHT) X(GRAPHICS_LENS) X(GRAPHICS_PERFORMANCE) X(AUTO_EXPOSURE) X(AUTO_EXPOSURE_HINT)    \
    X(EXPOSURE_COMPENSATION) X(COLOR_GRADING) X(BLOOM) X(BLOOM_STRENGTH) X(DREAM_STRENGTH) X(DREAM_HINT) X(GLARE_STRENGTH)   \
    X(LENS_FLARE) X(HEADLAMP) X(SUN_SHADOWS) X(INDIRECT_LIGHT) X(INDIRECT_PROBE_GI) X(INDIRECT_SKY) X(CONTACT_SHADOWS)       \
    X(WATER_REFLECTIONS) X(LIGHT_SHAFTS) X(LIGHT_SHAFT_STRENGTH) X(CLOUDS) X(DEPTH_OF_FIELD) X(MOTION_BLUR) X(VIGNETTE)      \
    X(FILM_GRAIN) X(UPSCALER) X(UPSCALER_TAAU) X(UPSCALER_DLSS) X(DLSS_MODE) X(DLSS_QUALITY) X(DLSS_BALANCED)                \
    X(DLSS_PERFORMANCE) X(RENDER_SCALE) X(INTERNAL_RESOLUTION) X(ANTI_ALIASING) X(VIEW_DISTANCE) X(DETAIL_DISTANCE)          \
    X(FAR_TREES) X(PARTICLES) X(ANIMALS) X(LIGHTNING)                                                                        \
    /* state of DLSS */                                                                                                      \
    X(DLSS_NOT_BUILT) X(DLSS_NOT_STARTED) X(DLSS_NO_EXTENSION) X(DLSS_START_FAILED) X(DLSS_PARAMETERS_FAILED)                \
    X(DLSS_UNSUPPORTED) X(DLSS_READY) X(DLSS_FEATURE_FAILED)                                                                 \
    /* controls and sound */                                                                                                 \
    X(SOUND_VOLUME) X(MOUSE_SENSITIVITY) X(MOVE_SPEED) X(WALK) X(CAMERA_SWAY) X(BINDINGS) X(ACTION_MOVE) X(ACTION_LOOK)      \
    X(ACTION_JUMP) X(ACTION_FLY) X(ACTION_SNEAK) X(ACTION_RUN) X(ACTION_HEADLAMP) X(ACTION_MAP) X(ACTION_SETTINGS)           \
    X(ACTION_DEBUG) X(ACTION_TYPE_NUMBER) X(KEYS_MOVE) X(KEYS_LOOK) X(KEYS_JUMP) X(KEYS_FLY) X(KEYS_SNEAK) X(KEYS_RUN)       \
    X(KEYS_HEADLAMP) X(KEYS_MAP) X(KEYS_SETTINGS) X(KEYS_DEBUG) X(KEYS_TYPE_NUMBER)                                          \
    /* moving to a place */                                                                                                  \
    X(TELEPORT_BIOMES) X(TELEPORT_GROUND) X(TELEPORT_CAVES) X(TELEPORT_PLACES) X(TELEPORT_HINT) X(TELEPORT_FAILED)           \
    X(PLACE_RIVER) X(PLACE_LAKE) X(PLACE_VALLEY) X(PLACE_WATERFALL) X(PLACE_VOLCANO) X(PLACE_CRATER_LAKE) X(PLACE_RUIN)      \
    X(PLACE_CAVE_ENTRANCE) X(PLACE_ROCK_WALL) X(PLACE_PEAK)                                                                  \
    /* surface biomes */                                                                                                     \
    X(BIOME_OCEAN) X(BIOME_COAST) X(BIOME_RAINFOREST) X(BIOME_SAVANNA) X(BIOME_DESERT) X(BIOME_TEMPERATE_FOREST)             \
    X(BIOME_GRASSLAND) X(BIOME_SWAMP) X(BIOME_CONIFEROUS) X(BIOME_TUNDRA) X(BIOME_ALPINE) X(BIOME_SNOW) X(BIOME_EXTREME)     \
    X(BIOME_AUTUMN) X(BIOME_CHERRY) X(BIOME_BADLANDS) X(BIOME_BAMBOO) X(BIOME_LAVENDER) X(BIOME_GLACIER)                     \
    X(BIOME_POLAR_DESERT) X(BIOME_MOSS_TUNDRA) X(BIOME_SNOWY_TAIGA) X(BIOME_BIRCH) X(BIOME_REDWOOD)                          \
    X(BIOME_TEMPERATE_RAINFOREST) X(BIOME_MOSS_FOREST) X(BIOME_FLOWER_MEADOW) X(BIOME_HEATH) X(BIOME_GINKGO)                 \
    X(BIOME_TERRACE_STEPPE) X(BIOME_DUNES) X(BIOME_GRAVEL_DESERT) X(BIOME_SALT_FLAT) X(BIOME_CACTUS_DESERT)                  \
    X(BIOME_MEDITERRANEAN) X(BIOME_BAOBAB) X(BIOME_RED_SAVANNA) X(BIOME_DRY_FOREST) X(BIOME_CLOUD_FOREST) X(BIOME_PEAT_BOG)  \
    X(BIOME_VOLCANIC) X(BIOME_KARST) X(BIOME_CANYON) X(BIOME_ICE_SHELF) X(BIOME_MANGROVE) X(BIOME_CORAL_COAST)               \
    X(BIOME_BLACK_BEACH) X(BIOME_REEDS) X(BIOME_OASIS) X(BIOME_HOT_SPRINGS)                                                  \
    /* cave biomes */                                                                                                        \
    X(CAVE_DRIPSTONE) X(CAVE_GRANITE) X(CAVE_CRYSTAL) X(CAVE_BASALT) X(CAVE_LAVA) X(CAVE_HALL) X(CAVE_MUSHROOM) X(CAVE_ICE)  \
    X(CAVE_MINE) X(PLACE_MINE_ENTRANCE)                                                                                       \
    /* the map */                                                                                                            \
    X(MAP_TRAVELLING) X(MAP_HELP) X(MAP_HELP_DEBUG) X(MAP_CAVES_AT_DEPTH) X(MAP_CAVE_HERE) X(MAP_PLACE_ON_LAND)              \
    X(PASSAGES_HELP) X(PASSAGES_HELP_DEBUG) X(PASSAGES_TITLE) X(PASSAGES_ABOVE) X(PASSAGES_SAME) X(PASSAGES_BELOW)           \
    X(PASSAGES_DAYLIGHT) X(PASSAGES_OUTSIDE) X(PASSAGES_ROCK) X(PASSAGES_PLACE)                                             \
    X(MAP_PLACE_IN_WATER)                                                                                                    \
    /* loading screen */                                                                                                     \
    X(LOADING_SHADERS) X(LOADING_SPAWN) X(LOADING_TERRAIN) X(LOADING_PLANTS)                                                 \
    /* debug overlay */                                                                                                      \
    X(DEBUG_GPU) X(DEBUG_STAGE) X(DEBUG_CPU) X(DEBUG_CHUNKS) X(DEBUG_TERRAIN) X(DEBUG_VALIDATION) X(DEBUG_VALIDATION_PASSED) \
    X(DEBUG_VALIDATION_FAILED) X(DEBUG_VALIDATION_DIFFERENCE) X(DEBUG_VRAM) X(DEBUG_POSITION) X(STAGE_CULLING) X(STAGE_GI)   \
    X(STAGE_SCENE) X(STAGE_SHAFTS) X(STAGE_TAA) X(STAGE_BLOOM) X(STAGE_COMPOSITE) X(STAGE_UI)

namespace merutilm::biome {

#define BIOME_SIM_TEXT_KEY(name) name,
    enum class TextKey : uint32_t { BIOME_SIM_TEXT_KEYS(BIOME_SIM_TEXT_KEY) COUNT };
#undef BIOME_SIM_TEXT_KEY
} // namespace merutilm::biome
