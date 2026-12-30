#ifndef PASSAGES_GLSL
#define PASSAGES_GLSL
//
// Created by Claude Opus 5.6 on 2026-12-30.
//
// The hollow of a cave that a vertical line meets, for the map of the caves. Mirrored by terrain/Passages.hpp.
// Needs density.glsl.

const uint PASSAGE_NONE = 0u;
const uint PASSAGE_OPEN = 1u;

// above the ground
const uint PASSAGE_OUTSIDE = 2u;

struct Passage {
    uint kind;

    // m: world y of what one stands on
    float ground;

    // m between the asked level and the hollow, 0: the level lies in it
    float away;

    // it belongs to a pit or an entrance
    bool daylight;
};

/**
 * The hollow at the level, or else the nearest one up to 25 m above or below it. Its ground is sought 100 m
 * down at most. Squeezes count only at the level: most of them lead nowhere.
 * One loop with a state: the compiler repeats terrainDensity at every place that calls it.
 */
Passage passageAt(TerrainColumn column, vec2 xz, float level, uint seed) {
    // m; a passage is at least 5.6 m high
    const float STEP = 2.5;
    const int REACH = 10, DEEPEST = 40, HALVINGS = 4;

    // m: voxels too coarse for caves and pits, only for caves, and for neither
    const float BARE = 16.0, PITS = 8.0, CAVES = 2.0;
    const uint OUTSIDE = 0u, SEEK = 1u, SINK = 2u, HALVE = 3u, LIGHT = 4u, SKY = 5u, DONE = 6u;

    Passage passage = Passage(PASSAGE_NONE, level, 0.0, false);
    uint state = level > column.height - 200.0 ? OUTSIDE : SEEK;
    int count = 0;
    float y = level, rock = level, above = level;
    [[dont_unroll]] for (int i = 0; i < 2 * REACH + DEEPEST + HALVINGS + 6 && state != DONE; ++i) {
        float voxel = state == OUTSIDE || state == SKY ? BARE : state == LIGHT ? PITS : CAVES;
        vec3 p = vec3(xz.x, y, xz.y);
        bool air = terrainDensity(column, p, seed, voxel) < 0.0;
        if (state == SEEK && y != level && squeezeDensity(p, seed) < 0.0) air = false;
        if (state == OUTSIDE) {
            state = air ? DONE : SEEK;
            if (air) passage = Passage(PASSAGE_OUTSIDE, column.height, 0.0, true);
        } else if (state == SEEK) {
            if (air) {
                passage.kind = PASSAGE_OPEN;
                passage.away = abs(y - level);
                above = y;

                // beside the level it may be the open air over the ground
                bool shallow = y != level && y > column.height - 200.0;
                state = shallow ? SKY : SINK;
                if (!shallow) y -= STEP;
                count = 0;
            } else if (count == 2 * REACH) {
                state = DONE;
            } else {
                // below first: one falls into it
                y = level + float(count / 2 + 1) * ((count & 1) == 0 ? -STEP : STEP);
                ++count;
            }
        } else if (state == SKY) {
            state = air ? DONE : SINK;
            if (air) passage = Passage(PASSAGE_NONE, level, 0.0, false);
            y -= STEP;
        } else if (state == SINK) {
            if (air && count < DEEPEST) {
                above = y;
                y -= STEP;
                ++count;
            } else {
                rock = y;
                y = 0.5 * (rock + above);
                state = HALVE;
                count = 0;
            }
        } else if (state == HALVE) {
            if (air) above = y;
            else rock = y;
            y = 0.5 * (rock + above);
            if (++count == HALVINGS) {
                passage.ground = y;

                // m: over the stones on the ground
                y += 2.0;
                state = LIGHT;
            }
        } else {
            passage.daylight = air;
            state = DONE;
        }
    }
    return passage;
}

#endif
