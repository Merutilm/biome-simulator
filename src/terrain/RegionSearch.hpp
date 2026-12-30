//
// Created by Claude Opus 5.5 on 2026-12-22.
// Modified by Claude Opus 5.6 on 2026-12-28.
// Modified by Claude Opus 5.6 on 2026-12-29.
// Modified by Claude Opus 5.6 on 2026-12-30.
//

#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <optional>
#include <thread>
#include <vector>
#include "Density.hpp"
#include "CaveBiome.hpp"
#include "Climate.hpp"
#include "TerrainLayout.hpp"
#include "Waterfalls.hpp"
#include "Parallel.hpp"

namespace merutilm::biome {

    struct SpawnPoint {
        glm::dvec3 eye;
        glm::dvec3 lookAt;
    };

    inline constexpr uint32_t SPAWN_SEARCH_ROWS = 121;

    // m, slopes on both sides of a stream that make a valley
    inline constexpr float VALLEY_DEPTH = 60.0f;

    /**
     * Picks a spawn for the seed: the 1280 m tile (within +-77 km) that mixes sea, lowland and mountains best, then a
     * lowland point in it, looking at the tile's highest point. CPU reference only (base height), about 6 s of work shared by
     * several threads.
     * rowsDone: counts the rows of tiles searched so far, up to SPAWN_SEARCH_ROWS
     */
    inline SpawnPoint findSpawn(const uint32_t seed, const float eyeHeight, std::atomic<uint32_t> *rowsDone = nullptr) {
        constexpr float TILE = 1280.0f;
        constexpr int32_t RADIUS = SPAWN_SEARCH_ROWS / 2;
        constexpr int32_t SAMPLES = 16;
        constexpr float STEP = TILE / SAMPLES;
        struct Best {
            float score = 0;
            glm::vec2 tile = {0, 0};
        };
        const auto searchRow = [seed](const int32_t tz) {
            Best best;
            for (int32_t tx = -RADIUS; tx <= RADIUS; ++tx) {
                const glm::vec2 origin = glm::vec2(tx, tz) * TILE;
                int32_t sea = 0, high = 0, mid = 0;
                for (int32_t z = 0; z < SAMPLES; ++z) {
                    for (int32_t x = 0; x < SAMPLES; ++x) {
                        float mountain;
                        const float h = calc::base_height_dry(origin + (glm::vec2(x, z) + 0.5f) * STEP, seed, &mountain);
                        if (h < Constants::SEA_LEVEL) ++sea;
                        else if (h > 60.0f) ++high;
                        else ++mid;
                    }
                }
                constexpr float N = SAMPLES * SAMPLES;
                const float fs = sea / N, fh = high / N, fm = mid / N;
                const bool coast = fs > 0.08f && fs < 0.3f;
                const bool mountains = fh > 0.15f && fh < 0.45f;
                if (const float score = coast && mountains ? fm + fh : 0.0f; score > best.score) {
                    best = {score, origin};
                }
            }
            return best;
        };
        std::vector<Best> rows(SPAWN_SEARCH_ROWS);
        inParallel(SPAWN_SEARCH_ROWS, allWorkers(), [&](const uint32_t row) {
            rows[row] = searchRow(static_cast<int32_t>(row) - RADIUS);
            if (rowsDone != nullptr) ++*rowsDone;
        });

        // the first one of equals
        const glm::vec2 bestTile = std::ranges::max_element(rows, {}, &Best::score)->tile;

        // inside the tile: lowland point nearest to the tile centre, and the highest point to look at
        glm::vec2 stand = bestTile + TILE * 0.5f;
        glm::vec2 peak = stand;
        float peakHeight = -1e9f;
        float bestDistance = 1e9f;
        for (int32_t z = 0; z < SAMPLES; ++z) {
            for (int32_t x = 0; x < SAMPLES; ++x) {
                const glm::vec2 p = bestTile + (glm::vec2(x, z) + 0.5f) * STEP;
                float mountain;
                const float h = calc::base_height(p, seed, &mountain);
                if (h > peakHeight) {
                    peakHeight = h;
                    peak = p;
                }
                const float distance = glm::length(p - (bestTile + TILE * 0.5f));
                if (h > 6.0f && h < 22.0f && distance < bestDistance) {
                    bestDistance = distance;
                    stand = p;
                }
            }
        }
        const float ground = calc::surface_height(stand.x, stand.y, seed);
        const float peakGround = calc::surface_height(peak.x, peak.y, seed);
        return {.eye = {stand.x, ground + eyeHeight, stand.y}, .lookAt = {peak.x, peakGround * 0.6f, peak.y}};
    }

    /** Longest open stretch (m, up to 120) from p among 16 horizontal directions; best: its direction. */
    inline float longestOpenRun(const uint32_t seed, const glm::vec3 p, glm::vec3 &best) {
        float longest = 0;
        best = {1, 0, 0};
        for (uint32_t k = 0; k < 16; ++k) {
            const float a = static_cast<float>(k) * 0.3926991f;
            const glm::vec3 dir = {std::cos(a), 0, std::sin(a)};
            float run = 0;
            while (run < 120.0f && calc::terrain_density(p + dir * (run + 2.0f), seed) < -0.3f) run += 2.0f;
            if (run > longest) {
                longest = run;
                best = dir;
            }
        }
        return longest;
    }

    /**
     * Debug / capture helper: an open cave point at height y near (x, z), looking along the longest open direction.
     * Spirals outward in 6 m steps up to +-3 km; uses the LOD-0 density (full caves).
     */
    inline std::optional<SpawnPoint> findCaveSpot(const uint32_t seed, const float y, const glm::vec2 near,
                                                  const float clearance = 6.0f, const float minRun = 50.0f,
                                                  const std::function<bool(glm::vec3)> &filter = {}, const int32_t rings = 500) {
        auto open = [&](const glm::vec3 p) { return calc::terrain_density(p, seed) < -0.3f; };
        constexpr float STEP = 6.0f;
        for (int32_t ring = 0; ring <= rings; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    if (ring > 0 && (side >= 2) && (i == -ring || i == ring)) continue; // corners once
                    const glm::vec3 p = {near.x + c.x * STEP, y, near.y + c.y * STEP};
                    if ((filter && !filter(p)) || !open(p) || !open(p + glm::vec3(0, 5, 0))) {
                        continue;
                    }
                    uint32_t sides = 0; // clearance in at least two opposite directions (fissures are narrow)
                    sides += open(p + glm::vec3(clearance, 0, 0)) && open(p - glm::vec3(clearance, 0, 0));
                    sides += open(p + glm::vec3(0, 0, clearance)) && open(p - glm::vec3(0, 0, clearance));
                    if (sides == 0) {
                        continue;
                    }
                    glm::vec3 bestDir;
                    if (longestOpenRun(seed, p, bestDir) < minRun) continue;
                    return SpawnPoint{glm::dvec3(p), glm::dvec3(p + bestDir * 40.0f - glm::vec3(0, 8, 0))};
                }
            }
        }
        return std::nullopt;
    }

    /** The lowest ground at xz and up to reach metres around it: in front of a cliff it lies far below the rock overhead. */
    inline float lowestGround(const uint32_t seed, const glm::vec2 xz, const float reach) {
        float lowest = calc::terrain_column(xz, seed).height;
        for (uint32_t k = 0; k < 16; ++k) {
            const float a = static_cast<float>(k % 8) * 0.7853982f;
            lowest = std::min(lowest, calc::terrain_column(xz + glm::vec2(std::cos(a), std::sin(a)) * (k < 8 ? reach : 0.5f * reach), seed).height);
        }
        return lowest;
    }

    /** f(cell of the mines) for the cells around a point, nearest rings first, until it returns a place. */
    template<typename F>
    std::optional<SpawnPoint> searchMines(const glm::vec2 near, const F &f) {
        constexpr int32_t RINGS = 60;
        const glm::ivec2 own = glm::ivec2(glm::floor(near / calc::MINE_CELL));
        for (int32_t ring = 0; ring <= RINGS; ++ring) {
            for (int32_t z = -ring; z <= ring; ++z) {
                const int32_t step = std::abs(z) == ring ? 1 : std::max(2 * ring, 1);
                for (int32_t x = -ring; x <= ring; x += step) {
                    if (auto spot = f(own + glm::ivec2(x, z))) return spot;
                }
            }
        }
        return std::nullopt;
    }

    /** Where an incline of the nearest mine reaches the open, seen from outside. */
    inline std::optional<SpawnPoint> findMineEntrance(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        return searchMines(near, [&](const glm::ivec2 cell) -> std::optional<SpawnPoint> {
            const std::optional<calc::MineSite> site = calc::mine_in_cell(cell, seed);
            if (!site) return std::nullopt;
            const float across = 0.5f * calc::mine_spacing(site->dice), end = site->radius - 60.0f;
            constexpr float STEP = 2.0f;

            // m between the ground and the floor of the incline that is the nearest one below it
            const auto under = [&](const float along) {
                const glm::vec2 xz = site->at(along, across);
                const float above = calc::surface_height(xz.x, xz.y, seed) - calc::mine_base(site->dice) - calc::MINE_GRADE * along;
                return above - calc::MINE_INCLINES * std::floor(above / calc::MINE_INCLINES);
            };
            float last = under(-end);
            for (float along = STEP - end; along < end; along += STEP) {
                const float now = under(along);

                // the ground comes down to the incline: its mouth looks up the way it climbs
                const bool mouth = now < 2.0f && last >= now && last < 8.0f;
                last = now;
                if (!mouth) continue;
                const glm::vec2 xz = site->at(along, across), outside = site->at(along + 11.0f, across + 2.5f);
                const calc::TerrainColumn column = calc::terrain_column(xz, seed);
                const bool closed = column.height < 8.0f || column.water.weight > 0.0f || column.cliff.rise > 0.0f;
                const float floor = calc::surface_height(xz.x, xz.y, seed), ground = calc::surface_height(outside.x, outside.y, seed);
                const glm::vec2 within = site->at(along - 12.0f, across);
                const float inside = calc::MINE_GRADE * -12.0f + floor + 1.4f;

                // in a slope: on flat land it is a hole that one sees only from its edge
                const bool slope = calc::surface_height(within.x, within.y, seed) - floor > 3.5f && ground < floor + 0.5f;
                if (closed || !slope || ground < floor - 8.0f || calc::terrain_density({within.x, inside, within.y}, seed) > 0.0f) continue;
                return SpawnPoint{.eye = {outside.x, ground + eyeHeight, outside.y}, .lookAt = {xz.x, floor + 0.8f, xz.y}};
            }
            return std::nullopt;
        });
    }

    /** In a drift of the nearest mine, some 40 m below the ground or deeper. */
    inline std::optional<SpawnPoint> findMineDrift(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        return searchMines(near, [&](const glm::ivec2 cell) -> std::optional<SpawnPoint> {
            const std::optional<calc::MineSite> site = calc::mine_in_cell(cell, seed);
            if (!site) return std::nullopt;
            const float ground = calc::surface_height(site->centre.x, site->centre.y, seed);
            if (ground < 50.0f) return std::nullopt;
            const calc::Mine middle = calc::mine_at(site->centre, seed);
            const float base = calc::mine_base(site->dice), spacing = calc::mine_spacing(site->dice);
            const auto top = static_cast<int32_t>(std::floor((ground - 50.0f - base) / calc::MINE_LEVEL));
            for (int32_t k = 0; k < 5 * 5 * 6; ++k) {
                const int32_t i = k % 5 - 2, j = k / 5 % 5 - 2, level = top - k / 25;
                if (!calc::mine_dug(middle, i, j, level, false)) continue;
                const auto at = [&](const float share) {
                    const float along = (static_cast<float>(i) + share) * calc::MINE_CROSS;
                    const glm::vec2 xz = site->at(along, static_cast<float>(j) * spacing + calc::mine_sway(along, j, level));
                    return glm::vec3(xz.x, base + calc::MINE_LEVEL * static_cast<float>(level) + eyeHeight, xz.y);
                };
                const glm::vec3 eye = at(0.3f), ahead = at(0.9f);

                // a cave may have taken the floor away, or a flank of the mountain come too near
                const bool open = calc::terrain_density(eye, seed) < -0.3f && calc::terrain_density(eye - glm::vec3(0, eyeHeight + 0.6f, 0), seed) > 0.1f;
                if (open && lowestGround(seed, {eye.x, eye.z}, 40.0f) - eye.y > 30.0f && calc::mine_at({eye.x, eye.z}, seed).share > 0.8f &&
                    calc::surface_height(eye.x, eye.z, seed) - eye.y < calc::MINE_DEPTH - 40.0f) {
                    return SpawnPoint{.eye = glm::dvec3(eye), .lookAt = glm::dvec3(ahead - glm::vec3(0, 1.0f, 0))};
                }
            }
            return std::nullopt;
        });
    }

    /**
     * Nearest open cave of a biome at most 700 m below the ground (points 500 m apart out to 15 km, then 3 km apart out to
     * 450 km), the eye eyeHeight above its floor, looking along its longest open stretch.
     */
    inline std::optional<SpawnPoint> findCaveBiomeSpot(const uint32_t seed, const glm::vec2 near, const CaveBiome target, const float eyeHeight) {
        if (target == CaveBiome::MINE) return findMineDrift(seed, near, eyeHeight);
        const auto below = [&](const glm::vec2 xz) -> std::optional<SpawnPoint> {
            const climate::ClimateColumn climate = climate::climate_column(xz, seed);
            float mountain;
            const float ground = calc::base_height_dry(xz, seed, &mountain);
            if (ground < 5.0f) return std::nullopt;
            const CaveSurroundings above = climate::cave_surroundings(climate, ground);
            const auto inside = [&](const glm::vec3 p) { return climate::cave_shares(p, ground - p.y, above, seed)[target] > 0.8f; };

            // the ground may fall away beside the start: the place itself has to lie in such a cave, not in an entrance
            const auto matches = [&](const glm::vec3 p) {
                const float over = calc::surface_height(p.x, p.z, seed);
                const CaveSurroundings surroundings = climate::cave_surroundings(climate::climate_column({p.x, p.z}, seed), over);
                return lowestGround(seed, {p.x, p.z}, 40.0f) - p.y > 30.0f && climate::cave_shares(p, over - p.y, surroundings, seed)[target] > 0.7f;
            };

            // a step away from the walls on every side: closer, the eye may lie behind the mesh
            // (basalt: tall columns stand at the walls)
            const float free = target == CaveBiome::BASALT ? 4.5f : 2.5f;
            const auto clear = [&](const glm::vec3 p) {
                bool open = true;
                for (uint32_t k = 0; k < 8 && open; ++k) {
                    const float a = static_cast<float>(k) * 0.7853982f;
                    open = calc::terrain_density(p + glm::vec3(std::cos(a), 0, std::sin(a)) * free, seed) < 0.0f;
                }
                return open;
            };
            for (const float depth: {70.0f, 110.0f, 160.0f, 230.0f, 320.0f, 450.0f, 700.0f}) {
                const float y = ground - depth;
                if (inside({xz.x, y, xz.y})) {
                    // the local search moves little: the ground above stays about the same
                    if (auto spot = findCaveSpot(seed, y, xz, target == CaveBiome::HALL ? 22.0f : 6.0f, 45.0f, inside, 25)) {
                        const glm::vec3 eye = spot->eye;
                        const float floor = calc::floor_below(eye.x, eye.y, eye.z, seed, 60.0f);
                        const glm::vec3 standing = {eye.x, floor + eyeHeight, eye.z};
                        glm::vec3 dir;
                        if (!std::isnan(floor) && clear(standing) && matches(standing) && longestOpenRun(seed, standing, dir) > 16.0f) {
                            return SpawnPoint{glm::dvec3(standing), glm::dvec3(standing + dir * 40.0f - glm::vec3(0, 5, 0))};
                        }
                    }
                }
            }
            return std::nullopt;
        };
        for (const auto &[spacing, first, last]: {std::tuple{500.0f, 0, 30}, std::tuple{3000.0f, 6, 150}}) {
            for (int32_t ring = first; ring <= last; ++ring) {
                for (int32_t i = -ring; i <= ring; ++i) {
                    for (const glm::ivec2 c: {glm::ivec2(i, -ring), glm::ivec2(i, ring), glm::ivec2(-ring, i), glm::ivec2(ring, i)}) {
                        if (auto spot = below(near + glm::vec2(c) * spacing)) return spot;
                    }
                }
            }
        }
        return std::nullopt;
    }

    /** Debug / capture helper: nearest column (2 km spiral, <= 400 km) whose seabed lies deeper than minFloorDepth. */
    inline std::optional<glm::vec2> findSea(const uint32_t seed, const glm::vec2 near, const float minFloorDepth) {
        for (int32_t ring = 0; ring <= 200; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    const glm::vec2 xz = near + glm::vec2(c) * 2000.0f;
                    float m;
                    if (calc::base_height_dry(xz, seed, &m) < -minFloorDepth) return xz;
                }
            }
        }
        return std::nullopt;
    }

    /**
     * Capture helper: nearest river or lake (open water at least ~1 m deep, above the sea), seen from its shore: the
     * nearest dry ground (>= 1 m above the water) in 24 directions, eye at eyeHeight, looking across the water. Samples
     * spacing metres apart out to 60 km, then coarser ones out to 360 km.
     */
    inline std::optional<SpawnPoint> findWaterSpot(const uint32_t seed, const glm::vec2 near,
                                                   const calc::InlandWater::Kind kind, const float eyeHeight,
                                                   const float maxTemperature = 100.0f, const float spacing = 150.0f) {
        constexpr int32_t RINGS = 400;
        constexpr float WIDE = 900.0f;
        for (int32_t ring = 0; ring <= RINGS; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    const glm::vec2 xz = near + glm::vec2(c) * spacing;
                    if (maxTemperature < 50.0f && calc::climate_temperature_sea(xz, seed) > maxTemperature + 3.0f) continue;
                    const calc::InlandWater w = calc::inland_water(xz, seed);
                    if (w.kind != kind || w.level < 2.0f) continue;
                    if (calc::climate_temperature_sea(xz, seed) - 0.0065f * w.level > maxTemperature) continue;
                    float m;
                    if (calc::base_height(xz, seed, &m) > w.level - 1.0f) continue;
                    if (calc::surface_height(xz.x, xz.y, seed) > w.level - 0.6f) continue;
                    // shore: nearest dry ground
                    float best = 1e9f;
                    glm::vec2 shore{};
                    for (uint32_t a = 0; a < 24; ++a) {
                        const glm::vec2 dir = {std::cos(a * 0.2618f), std::sin(a * 0.2618f)};
                        for (float d = 4.0f; d < 1500.0f; d += 4.0f) {
                            const glm::vec2 q = xz + dir * d;
                            if (calc::surface_height(q.x, q.y, seed) > w.level + 1.0f) {
                                if (d < best) {
                                    best = d;
                                    shore = q + dir * 6.0f;
                                }
                                break;
                            }
                        }
                    }
                    if (best > 1e8f) continue;
                    const float y = calc::surface_height(shore.x, shore.y, seed);
                    const glm::vec2 across = xz + (xz - shore) * 1.5f;
                    return SpawnPoint{.eye = {shore.x, y + eyeHeight, shore.y},
                                      .lookAt = {across.x, w.level, across.y}};
                }
            }
        }
        return spacing < WIDE ? findWaterSpot(seed, near, kind, eyeHeight, maxTemperature, WIDE) : std::nullopt;
    }

    /** On the highest point of the rim of the nearest crater with lava or with a lake, out to 600 km, looking down into it. */
    inline std::optional<SpawnPoint> findCrater(const uint32_t seed, const glm::vec2 near, const bool lava, const float eyeHeight) {
        constexpr int32_t RINGS = 55, DIRECTIONS = 24;
        const glm::ivec2 first = glm::ivec2(glm::floor(near / calc::VOLCANO_CELL));
        std::optional<SpawnPoint> spot;
        for (int32_t ring = 0; ring <= RINGS && !spot; ++ring) {
            for (int32_t z = -ring; z <= ring && !spot; ++z) {
                const int32_t stride = ring == 0 || std::abs(z) == ring ? 1 : 2 * ring;
                for (int32_t x = -ring; x <= ring && !spot; x += stride) {
                    glm::vec2 centre;
                    const float radius = calc::volcano_place(first + glm::ivec2(x, z), seed, centre);
                    if (radius <= 0.0f || calc::zone_ground(centre, seed).biome != Biome::VOLCANIC) continue;
                    const calc::Crater crater = calc::dry_land(centre, calc::continent(centre, seed), seed).crater;
                    const bool here = crater.share < 0.5f && crater.lava == lava;
                    float highest = -1e9f;
                    for (uint32_t k = 0; k < DIRECTIONS && here; ++k) {
                        const float a = 6.2831853f * static_cast<float>(k) / DIRECTIONS;
                        const glm::vec2 way = {std::cos(a), std::sin(a)};
                        float d = 0.3f * crater.radius;
                        while (d < 2.0f * crater.radius && calc::dry_land(centre + d * way, calc::continent(centre + d * way, seed), seed).crater.share < 0.97f) d += 5.0f;
                        const glm::vec2 rim = centre + d * way;
                        const float height = calc::surface_height(rim.x, rim.y, seed);
                        if (height > highest) {
                            highest = height;
                            spot = SpawnPoint{.eye = {rim.x, height + eyeHeight, rim.y}, .lookAt = {centre.x, crater.level, centre.y}};
                        }
                    }
                }
            }
        }
        return spot;
    }

    /** The lowest dry place on either bank of a stream whose middle is at middle; across: horizontal, over the stream. */
    inline std::optional<glm::dvec3> findBank(const uint32_t seed, const glm::vec2 middle, const glm::vec2 across, const float halfWidth) {
        std::optional<glm::dvec3> best;
        for (uint32_t k = 0; k < 160; ++k) {
            const float side = (k % 2 == 0 ? 1.0f : -1.0f) * (0.5f * halfWidth + 1.5f * static_cast<float>(k / 2));
            const glm::vec2 stand = middle + across * side;
            const calc::TerrainColumn column = calc::terrain_column(stand, seed);
            const float ground = calc::surface_height(column, seed);
            const bool dry = ground > 0.5f && (column.water.kind == calc::InlandWater::NONE || ground > column.water.level + 0.4f);
            if (dry && (!best || ground < best->y)) best = glm::dvec3(stand.x, ground, stand.y);
        }
        return best;
    }

    /** m by which the lower one of the two slopes beside a stream rises above its water, at most 350 m away from it. */
    inline float valleyDepth(const uint32_t seed, const calc::ChannelSegment &segment) {
        const glm::vec2 way = segment.to - segment.from;
        if (glm::length(way) < 0.1f) return 0.0f;
        const glm::vec2 across = glm::vec2(-way.y, way.x) / glm::length(way);
        const auto rise = [&](const float side) {
            float highest = -1e9f, mountain;
            for (const float distance: {120.0f, 220.0f, 350.0f}) {
                highest = std::max(highest, calc::base_height_dry(segment.from + across * side * distance, seed, &mountain));
            }
            return highest - segment.level.x;
        };
        const float left = rise(1.0f);
        return left < VALLEY_DEPTH ? left : std::min(left, rise(-1.0f));
    }

    /**
     * On the bank of the nearest stream (about 70 km around at most) between two slopes of VALLEY_DEPTH or more, looking up
     * the valley. Not in dry land, where a stream only leaves an oasis.
     */
    inline std::optional<SpawnPoint> findValley(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        constexpr int32_t RINGS = 3;
        constexpr float AHEAD = 260.0f, DRY = 0.4f;
        using Segments = std::vector<calc::ChannelSegment>;
        const glm::ivec2 middle = glm::ivec2(glm::floor(near / calc::WATER_TILE));
        const auto standAt = [&](const Segments &segments, const size_t here) -> std::optional<SpawnPoint> {
            // against the stream
            size_t there = here;
            float along = 0.0f;
            while (there > 0 && segments[there - 1].channel == segments[here].channel && along < AHEAD) {
                --there;
                along += glm::distance(segments[there].from, segments[there].to);
            }
            const calc::ChannelSegment &segment = segments[here], &ahead = segments[there];
            if (along < AHEAD || valleyDepth(seed, segment) < VALLEY_DEPTH || valleyDepth(seed, ahead) < VALLEY_DEPTH) return std::nullopt;
            if (climate::sample(segment.from, segment.level.x, 1.0f, seed).humidity < DRY) return std::nullopt;
            const glm::vec2 way = glm::normalize(segment.to - segment.from);
            const auto bank = findBank(seed, segment.from, {-way.y, way.x}, segment.halfWidth.x);
            if (!bank || bank->y > segment.level.x + 6.0f) return std::nullopt;
            const glm::dvec3 eye = *bank + glm::dvec3(0, eyeHeight, 0);
            const glm::dvec3 target = {ahead.from.x, ahead.level.x + 0.4f * VALLEY_DEPTH, ahead.from.y};

            // the valley may bend, but no slope stands right in front of the eyes
            for (const double share: {0.1, 0.2, 0.35, 0.5}) {
                const glm::dvec3 between = glm::mix(eye, target, share);
                if (calc::surface_height(static_cast<float>(between.x), static_cast<float>(between.z), seed) > between.y) return std::nullopt;
            }
            return SpawnPoint{.eye = eye, .lookAt = target};
        };
        struct Place {
            float away;
            const Segments *segments;
            size_t index;
        };
        std::optional<SpawnPoint> best;
        for (int32_t ring = 0; ring <= RINGS && !best; ++ring) {
            std::vector<std::future<const calc::WaterTile *>> tiles;
            for (int32_t k = 0; k < (2 * ring + 1) * (2 * ring + 1); ++k) {
                const glm::ivec2 c = {k % (2 * ring + 1) - ring, k / (2 * ring + 1) - ring};
                if (std::max(std::abs(c.x), std::abs(c.y)) != ring) continue;

                // a tile that nobody has needed yet takes a second
                tiles.push_back(std::async(std::launch::async, [tile = middle + c, seed] { return &calc::water_tile(tile, seed); }));
            }
            std::vector<Place> places;
            for (std::future<const calc::WaterTile *> &tile: tiles) {
                const Segments &segments = tile.get()->segments;
                for (size_t i = 0; i < segments.size(); i += 4) places.push_back({glm::distance(segments[i].from, near), &segments, i});
            }
            std::ranges::sort(places, {}, &Place::away);
            for (size_t i = 0; i < places.size() && !best; ++i) best = standAt(*places[i].segments, places[i].index);
        }
        return best;
    }

    /** The bank below the nearest waterfall within 80 km, looking at the falling water. */
    inline std::optional<SpawnPoint> findWaterfall(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        const std::optional<Waterfall> fall = nearestWaterfall(seed, near, 80000.0f);
        if (!fall) return std::nullopt;
        const float back = 22.0f + 1.1f * fall->drop();
        const auto bank = findBank(seed, fall->lip - fall->upstream * back, {-fall->upstream.y, fall->upstream.x}, fall->halfWidth);
        if (!bank) return std::nullopt;
        return SpawnPoint{.eye = *bank + glm::dvec3(0, eyeHeight, 0), .lookAt = {fall->lip.x, fall->lower + 0.45f * fall->drop(), fall->lip.y}};
    }

    /**
     * In front of the nearest cave entrance at the foot of a cliff that can be walked into (55 km around at most),
     * looking into it.
     */
    inline std::optional<SpawnPoint> findCaveMouth(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        constexpr int32_t RINGS = 50;
        constexpr float IN_FRONT = 30.0f, INSIDE = 22.0f;
        const glm::ivec2 first = glm::ivec2(glm::floor(near / calc::MOUTH_CELL));
        const auto mouthAt = [&](const glm::ivec2 cell, const bool canyon) -> std::optional<SpawnPoint> {
            glm::vec2 entrance, inward;
            if (!calc::mouth_in_cell(cell, canyon, seed, entrance, inward)) return std::nullopt;
            const calc::TerrainColumn behind = calc::terrain_column(entrance + inward * INSIDE, seed);
            const calc::Cliff &cliff = behind.cliff;
            if (cliff.canyon != canyon || cliff.rise < 35.0f || behind.mouth.open < 1.0f) return std::nullopt;

            // open behind the wall, with rock above
            const float floor = cliff.low - calc::MOUTH_DROP * (INSIDE - 12.0f) / calc::MOUTH_LENGTH;
            if (calc::is_solid(behind, floor + 4.0f, seed) || !calc::is_solid(behind, cliff.low + 20.0f, seed)) return std::nullopt;
            const glm::vec2 stand = entrance - inward * IN_FRONT;
            const calc::TerrainColumn front = calc::terrain_column(stand, seed);
            const float ground = calc::surface_height(front, seed);
            const bool dry = ground > 1.0f && (front.water.kind == calc::InlandWater::NONE || ground > front.water.level + 0.3f);
            if (!dry || std::abs(ground - cliff.low) > 8.0f) return std::nullopt;
            return SpawnPoint{.eye = {stand.x, ground + eyeHeight, stand.y}, .lookAt = {entrance.x, cliff.low + 5.0f, entrance.y}};
        };
        std::optional<SpawnPoint> best;
        for (int32_t ring = 0; ring <= RINGS && !best; ++ring) {
            for (int32_t z = -ring; z <= ring; ++z) {
                // the inner rows of a ring have two cells
                const int32_t step = ring == 0 || std::abs(z) == ring ? 1 : 2 * ring;
                for (int32_t x = -ring; x <= ring; x += step) {
                    for (const bool canyon: {false, true}) {
                        const auto spot = mouthAt(first + glm::ivec2(x, z), canyon);
                        const auto distance = [near](const SpawnPoint &at) { return glm::distance(glm::dvec2(at.eye.x, at.eye.z), glm::dvec2(near)); };
                        if (spot && (!best || distance(*spot) < distance(*best))) best = spot;
                    }
                }
            }
        }
        return best;
    }

    /** In front of the nearest rock wall of 800 m or more (450 km around at most), at 0.9 of its height from it, looking up at it. */
    inline std::optional<SpawnPoint> findRockWall(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        constexpr float STEP = 1500.0f, HIGH = 800.0f;
        constexpr int32_t RINGS = 300;
        const auto frontOf = [&](glm::vec2 xz) -> std::optional<SpawnPoint> {
            if (calc::wall_place(xz, seed).region < 0.10f) return std::nullopt;

            // onto the line of the wall
            calc::Cliff cliff;
            for (uint32_t i = 0; i < 6; ++i) {
                cliff = calc::terrain_column(xz, seed).cliff;
                if (cliff.wall < 0.5f * HIGH || std::abs(cliff.line.distance) > 2.0f * STEP) return std::nullopt;
                xz -= cliff.line.inward * cliff.line.distance;
            }
            if (cliff.wall < HIGH || std::abs(cliff.line.distance) > 40.0f) return std::nullopt;
            const glm::vec2 stand = xz - cliff.line.inward * 0.9f * cliff.wall;
            const calc::TerrainColumn front = calc::terrain_column(stand, seed);
            const float ground = calc::surface_height(front, seed);
            const bool dry = ground > 1.0f && (front.water.kind == calc::InlandWater::NONE || ground > front.water.level + 0.3f);
            const float top = calc::terrain_column(xz + cliff.line.inward * 300.0f, seed).height;

            // the foot in sight
            if (!dry || top - ground < 0.85f * HIGH) return std::nullopt;
            return SpawnPoint{.eye = {stand.x, ground + eyeHeight, stand.y}, .lookAt = {xz.x, glm::mix(ground, top, 0.45f), xz.y}};
        };
        for (int32_t ring = 0; ring <= RINGS; ++ring) {
            for (int32_t z = -ring; z <= ring; ++z) {
                // the inner rows of a ring have two points
                const int32_t step = ring == 0 || std::abs(z) == ring ? 1 : 2 * ring;
                for (int32_t x = -ring; x <= ring; x += step) {
                    if (const auto spot = frontOf(near + glm::vec2(x, z) * STEP)) return spot;
                }
            }
        }
        return std::nullopt;
    }

    /** Debug / capture helper: nearest doline (300 m cells) with a cenote pit in clear karst, viewed from above its rim. */
    inline std::optional<SpawnPoint> findCenote(const uint32_t seed, const glm::vec2 near) {
        for (int32_t ring = 0; ring <= 120; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    const glm::vec2 xz = near + glm::vec2(c) * 300.0f;
                    calc::Doline dl;
                    if (!calc::doline_at(xz, seed, dl) || dl.pitDepth < 200.0f) continue;
                    float m;
                    const float h = calc::base_height(dl.centre, seed, &m);
                    if (h < 10.0f || calc::karst_mask(dl.centre, h + dl.depth, seed) < 0.6f) continue;
                    if (calc::pit_opening(calc::terrain_column(dl.centre, seed).water.reach) < 0.8f) continue;
                    const float ex = dl.centre.x + dl.radius * 1.3f;
                    const glm::vec3 eye = {ex, calc::surface_height(ex, dl.centre.y, seed) + 25.0f, dl.centre.y};
                    return SpawnPoint{glm::dvec3(eye), glm::dvec3(dl.centre.x, h - 60.0f, dl.centre.y)};
                }
            }
        }
        return std::nullopt;
    }

    /**
     * Nearest flat dry land for the tree lineup (6 columns x 4 rows, 24 x 26 m): every sampled ground height in
     * 3 .. 80 m with less than 12 m relief. Returns the centre of the first row (y = its ground height).
     */
    inline glm::dvec3 findLineupSite(const uint32_t seed, const glm::vec2 near) {
        for (int32_t ring = 0; ring <= 120; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    const glm::vec2 centre = near + glm::vec2(c) * 40.0f;
                    float lo = 1e9f, hi = -1e9f;
                    for (int32_t z = -3; z <= 4; ++z) // includes the camera spot ~50 m in front
                        for (int32_t x = -3; x <= 3; ++x) {
                            const float h = calc::surface_height(centre.x + x * 24.0f, centre.y + z * 26.0f, seed);
                            lo = std::min(lo, h);
                            hi = std::max(hi, h);
                        }
                    if (lo > 3.0f && hi < 80.0f && hi - lo < 7.0f) {
                        return {centre.x, calc::surface_height(centre.x, centre.y, seed), centre.y};
                    }
                }
            }
        }
        return {near.x, calc::surface_height(near.x, near.y, seed), near.y};
    }

    /**
     * Nearest place of a biome that follows the ground (rings of 300 m samples, or of stepSize, out to 90 km, extreme: 5 km out to 1500 km,
     * alpine and snow: 1 km out to 300 km), or any biome within rings * 300 m: the biome must be primary with a small blend at
     * the sample and at four neighbours 150 m away (coast: next to the sea; alpine, snow, extreme: high,
     * rugged mountains, the sample alone). The eye
     * is placed eyeHeight above the true surface, looking toward the most open of 16 directions. Dunes,
     * terraces and karst: toward the greatest of their shapes. Where there are none in view the search goes on for
     * FARTHER rings.
     */
    inline std::optional<SpawnPoint> findBiomeSpotAround(const uint32_t seed, const glm::vec2 near, const Biome target,
                                                         const float eyeHeight, const int32_t rings = 300, const float stepSize = 300.0f) {
        const bool summits = target == Biome::ALPINE || target == Biome::SNOW || target == Biome::EXTREME; // small, rugged
        const bool coast = climate::is_coast(target);

        // least rise of the ground ahead (height / distance) that shows what the biome is known for
        const float shape = target == Biome::KARST ? 0.35f : target == Biome::DUNES || target == Biome::TERRACE_STEPPE ? 0.06f : 0.0f;
        const auto classify = [&](const glm::vec2 xz, float &height, float &mountain) {
            height = calc::base_height(xz, seed, &mountain);
            const float bx = calc::base_height(xz + glm::vec2(4, 0), seed, &mountain) - height;
            const float bz = calc::base_height(xz + glm::vec2(0, 4), seed, &mountain) - height;
            calc::base_height(xz, seed, &mountain);
            const float upY = 4.0f / std::sqrt(16.0f + bx * bx + bz * bz);
            return climate::sample(climate::climate_column(xz, seed), height, upY, calc::inland_water(xz, seed));
        };
        const auto matches = [&](const glm::vec2 xz) {
            float h, m;
            const BiomeSample s = classify(xz, h, m);

            // between the trees and the snow
            if (target == Biome::ALPINE) return s.primary == target && s.temperature > -7.0f && s.temperature < 0.0f && h > 1200.0f;
            if (target == Biome::SNOW) return s.primary == Biome::SNOW && h > 2500.0f;     // snowfields on the ranges
            if (coast) return s.primary == target && h > 1.6f;
            if (climate::is_shore(target)) return s.primary == target;
            return s.primary == target && s.blend < 0.2f;
        };
        const float step = target == Biome::EXTREME ? 5000.0f : summits ? 1000.0f : stepSize;
        constexpr int32_t FARTHER = 25;
        std::optional<SpawnPoint> plain;
        int32_t last = rings;
        for (int32_t ring = 0; ring <= last; ++ring) {
            for (int32_t i = -ring; i <= ring; ++i) {
                for (int32_t side = 0; side < 4; ++side) {
                    if (ring > 0 && (side >= 2) && (i == -ring || i == ring)) continue; // corners once
                    const glm::ivec2 c = side == 0 ? glm::ivec2(i, -ring) : side == 1 ? glm::ivec2(i, ring)
                                       : side == 2 ? glm::ivec2(-ring, i) : glm::ivec2(ring, i);
                    const glm::vec2 xz = near + glm::vec2(c) * step;
                    if (!matches(xz)) continue;
                    bool ok = true;
                    if (coast) {
                        ok = false;
                        for (const glm::vec2 o: {glm::vec2(120, 0), glm::vec2(-120, 0), glm::vec2(0, 120), glm::vec2(0, -120)}) {
                            float mtn;
                            if (calc::base_height(xz + o, seed, &mtn) < -3.0f) ok = true;
                        }
                    } else if (!summits && !climate::is_shore(target)) {
                        for (const glm::vec2 o: {glm::vec2(150, 0), glm::vec2(-150, 0), glm::vec2(0, 150), glm::vec2(0, -150)}) {
                            if (!matches(xz + o)) ok = false;
                        }
                    }
                    if (!ok) continue;
                    const float ground = calc::surface_height(xz.x, xz.y, seed);
                    const calc::InlandWater water = calc::inland_water(xz, seed);
                    if (ground < 0.8f || (water.kind != calc::InlandWater::NONE && ground < water.level + 0.4f)) continue;
                    // stand on walkable ground (a vantage point, not a cliff edge or a 40 degree flank)
                    {
                        float steepest = 0.0f;
                        for (const glm::vec2 o: {glm::vec2(5, 0), glm::vec2(-5, 0), glm::vec2(0, 5), glm::vec2(0, -5)}) {
                            steepest = std::max(steepest, std::abs(calc::surface_height(xz.x + o.x, xz.y + o.y, seed) - ground) / 5.0f);
                        }
                        if (steepest > (summits ? 0.6f : 0.35f)) continue;
                    }
                    // most open direction: smallest max elevation angle of the terrain 3 .. 400 m ahead (true surface
                    // near the eye: hillocks, ledges and cliffs of the 3D density; base height beyond 90 m)
                    // per direction: near obstruction (true surface 3 .. 90 m), far obstruction / peaks / sea terms
                    float nearW[16], restW[16];
                    float most = 0.0f;
                    for (uint32_t k = 0; k < 16; ++k) {
                        const float a = 6.2831853f * static_cast<float>(k) / 16.0f;
                        const glm::vec2 dir = {std::cos(a), std::sin(a)};
                        float nearWorst = -1e9f;
                        for (const float d: {3.0f, 6.0f, 10.0f, 20.0f, 45.0f, 90.0f}) {
                            const glm::vec2 q = xz + dir * d;
                            const float h = calc::surface_height(q.x, q.y, seed);
                            nearWorst = std::max(nearWorst, (h - ground - eyeHeight) / d);
                        }
                        float worst = -1e9f;
                        // looking over a drop shows sky and far haze only: prefer views where the ground stays in frame
                        {
                            const glm::vec2 q = xz + dir * 30.0f;
                            const float drop = (calc::surface_height(q.x, q.y, seed) - ground) / 30.0f;
                            if (drop < -0.3f) worst = (-0.3f - drop) * 1.5f;
                        }
                        for (const float d: {160.0f, 260.0f, 400.0f}) {
                            float mtn;
                            const float h = calc::base_height(xz + dir * d, seed, &mtn);
                            worst = std::max(worst, (h - ground - eyeHeight) / d);
                        }
                        if (coast) {
                            float mtn; // face the sea
                            if (calc::base_height(xz + dir * 150.0f, seed, &mtn) > -1.0f) worst += 10.0f;
                        }
                        if (summits) {
                            // face the peaks: reward high terrain 1.5 - 6 km away
                            float peak = -1e9f;
                            for (const float d: {1500.0f, 3000.0f, 6000.0f}) {
                                float mtn;
                                peak = std::max(peak, (calc::base_height(xz + dir * d, seed, &mtn) - ground) / d);
                            }
                            worst = std::max(worst, 0.0f) * 2.0f - peak;
                        }
                        if (shape > 0.0f) {
                            float rise = 0.0f;
                            for (const float d: {60.0f, 100.0f, 160.0f, 260.0f, 400.0f}) {
                                float mtn;
                                rise = std::max(rise, (calc::base_height(xz + dir * d, seed, &mtn) - ground - eyeHeight) / d);
                            }
                            worst = -rise;
                            most = std::max(most, rise);
                        }
                        nearW[k] = nearWorst;
                        restW[k] = worst;
                    }
                    // the frame is ~70 degrees wide: a slope beside the view direction fills half of it, so the
                    // near obstruction counts over the neighbouring directions too (+-22.5 deg), and weighs most
                    float best = 1e9f;
                    float bestNear = 1e9f;
                    glm::vec2 bestDir = {1, 0};
                    for (uint32_t k = 0; k < 16; ++k) {
                        const float nearCone = std::max(nearW[k], std::max(nearW[(k + 15) % 16], nearW[(k + 1) % 16]));
                        const float score = shape > 0.0f ? std::max(nearCone - 0.25f, 0.0f) * 6.0f + restW[k]
                                                         : std::max(nearCone, 0.0f) * 6.0f + std::max(nearW[k], restW[k]);
                        if (score < best) {
                            best = score;
                            bestNear = nearCone;
                            const float a = 6.2831853f * static_cast<float>(k) / 16.0f;
                            bestDir = {std::cos(a), std::sin(a)};
                        }
                    }
                    // a view blocked within 90 m in every direction (gully, against a cliff): try the next sample
                    if (bestNear > (shape > 0.0f || target == Biome::ALPINE ? 0.35f : target == Biome::SNOW ? 0.15f : 0.2f)) continue;
                    const glm::dvec3 eye = {xz.x, ground + eyeHeight, xz.y};
                    const SpawnPoint spot = {eye, eye + glm::dvec3(bestDir.x, 0.0, bestDir.y) * 100.0};
                    if (most >= shape) return spot;
                    if (!plain) {
                        plain = spot;
                        last = std::min(rings, ring + FARTHER);
                    }
                }
            }
        }
        return plain;
    }

    /** The nearest beach of a kind other than sand: every 3 km out to 900 km where the climate is right and the sea near. */
    inline std::optional<SpawnPoint> findCoastSpot(const uint32_t seed, const glm::vec2 near, const Biome target, const float eyeHeight) {
        constexpr int32_t RINGS = 300, SPOT_RINGS = 10;
        constexpr float STEP = 3000.0f;
        std::optional<SpawnPoint> spot;
        for (int32_t ring = 0; ring <= RINGS && !spot; ++ring) {
            for (int32_t z = -ring; z <= ring && !spot; ++z) {
                // the inner rows of a ring have two samples
                const int32_t stride = ring == 0 || std::abs(z) == ring ? 1 : 2 * ring;
                for (int32_t x = -ring; x <= ring && !spot; x += stride) {
                    const glm::vec2 xz = near + glm::vec2(x, z) * STEP;
                    const BiomeSample kind = climate::coast_sample(climate::climate_column(xz, seed));
                    float mountain;
                    if (kind.primary == target && kind.blend < 0.3f && std::abs(calc::base_height(xz, seed, &mountain)) < 40.0f) {
                        spot = findBiomeSpotAround(seed, xz, target, eyeHeight, SPOT_RINGS);
                    }
                }
            }
        }
        return spot;
    }

    /** The nearest lake within 900 km whose banks are of a kind: reeds, oasis or hot springs. */
    inline std::optional<SpawnPoint> findShoreSpot(const uint32_t seed, const glm::vec2 near, const Biome target, const float eyeHeight) {
        constexpr int32_t RINGS = 100, SPOT_RINGS = 40;
        constexpr float SPOT_STEP = 20.0f;
        const glm::ivec2 first = glm::ivec2(glm::floor(near / calc::LAKE_CELL));
        std::optional<SpawnPoint> spot;
        for (int32_t ring = 0; ring <= RINGS && !spot; ++ring) {
            for (int32_t z = -ring; z <= ring && !spot; ++z) {
                const int32_t stride = ring == 0 || std::abs(z) == ring ? 1 : 2 * ring;
                for (int32_t x = -ring; x <= ring && !spot; x += stride) {
                    glm::vec2 centre;
                    float radius;
                    if (calc::lake_in_cell(first + glm::ivec2(x, z), seed, centre, radius)) {
                        const climate::ClimateColumn column = climate::climate_column(centre, seed);
                        const bool wanted = climate::shore_sample(column, column.temperatureSea - 0.0065f * column.level).primary == target;
                        if (wanted && calc::inland_water(centre, seed).kind == calc::InlandWater::LAKE) {
                            spot = findBiomeSpotAround(seed, centre, target, eyeHeight, SPOT_RINGS, SPOT_STEP);
                        }
                    }
                }
            }
        }
        return spot;
    }

    /** The place of a biome nearest to near: the biomes of the zones are looked up zone by zone, out to 1200 km. */
    inline std::optional<SpawnPoint> findBiomeSpot(const uint32_t seed, const glm::vec2 near, const Biome target,
                                                   const float eyeHeight) {
        constexpr int32_t ZONE_RINGS = 50;

        // a zone reaches about 12 km from its centre
        constexpr uint32_t SPOT_RINGS = 36;
        const bool ground = target == Biome::OCEAN || target == Biome::COAST || target == Biome::ALPINE || target == Biome::SNOW ||
                            target == Biome::EXTREME;
        if (ground) return findBiomeSpotAround(seed, near, target, eyeHeight);
        if (climate::is_coast(target)) return findCoastSpot(seed, near, target, eyeHeight);
        if (climate::is_shore(target)) return findShoreSpot(seed, near, target, eyeHeight);
        const glm::vec2 first = calc::zone_place(near, seed) / calc::ZONE_CELL;
        const int32_t row = static_cast<int32_t>(std::floor(first.y / calc::ZONE_ROW + 0.5f));
        const int32_t column = static_cast<int32_t>(std::floor(first.x + 0.5f));
        std::vector<glm::vec2> centres;
        for (int32_t z = -ZONE_RINGS; z <= ZONE_RINGS; ++z) {
            for (int32_t x = -ZONE_RINGS; x <= ZONE_RINGS; ++x) {
                const glm::vec2 centre = calc::zone_unturn(calc::zone_centre({column + x, row + z}, seed));

                // the borders are moved: so is the middle of the zone
                centres.push_back(centre - calc::zone_unturn(calc::zone_place(centre, seed) - calc::zone_turn(centre)));
            }
        }
        std::ranges::sort(centres, {}, [near](const glm::vec2 centre) { return glm::distance(centre, near); });
        std::optional<SpawnPoint> spot;
        for (size_t i = 0; i < centres.size() && !spot; ++i) {
            const climate::ZoneBiome zone = climate::zone_at(centres[i], seed).first;
            float mountain;
            const bool wanted = target == Biome::SWAMP ? zone.swampy : zone.biome == target;
            if (wanted && calc::base_height_dry(centres[i], seed, &mountain) > -50.0f) {
                spot = findBiomeSpotAround(seed, centres[i], target, eyeHeight, SPOT_RINGS);
            }
        }
        return spot;
    }

    /**
     * The highest summit within 1500 km: samples 5 km apart, then a climb from each of the best ones. The eye is placed
     * eyeHeight above it, looking in the most open direction. About 1 s of work shared by
     * several threads.
     */
    inline std::optional<SpawnPoint> findHighestPeak(const uint32_t seed, const glm::vec2 near, const float eyeHeight) {
        constexpr int32_t RADIUS = 300, DIRECTIONS = 16;
        constexpr float STEP = 5000.0f, FINEST = 4.0f;
        const auto heightAt = [seed](const glm::vec2 xz) {
            float mountain;
            return calc::base_height_dry(xz, seed, &mountain);
        };
        const auto direction = [](const uint32_t k) {
            const float a = 6.2831853f * static_cast<float>(k) / static_cast<float>(DIRECTIONS);
            return glm::vec2(std::cos(a), std::sin(a));
        };
        struct Summit {
            float height = -1e9f;
            glm::vec2 xz = {};
        };
        const auto searchRow = [&](const int32_t z) {
            Summit best;
            for (int32_t x = -RADIUS; x <= RADIUS; ++x) {
                const glm::vec2 xz = near + glm::vec2(x, z) * STEP;
                if (const float h = heightAt(xz); h > best.height) best = {h, xz};
            }
            for (float stride = STEP * 0.5f; stride > FINEST; stride *= 0.7f) {
                for (uint32_t k = 0; k < DIRECTIONS; ++k) {
                    const glm::vec2 xz = best.xz + direction(k) * stride;
                    if (const float h = heightAt(xz); h > best.height) best = {h, xz};
                }
            }
            return best;
        };
        std::vector<Summit> rows(2 * RADIUS + 1);
        inParallel(static_cast<uint32_t>(rows.size()), allWorkers(), [&](const uint32_t row) { rows[row] = searchRow(static_cast<int32_t>(row) - RADIUS); });
        const Summit top = *std::ranges::max_element(rows, {}, &Summit::height);
        if (top.height < Constants::SEA_LEVEL) return std::nullopt;

        const float ground = calc::surface_height(top.xz.x, top.xz.y, seed);
        glm::vec2 ahead = direction(0);
        float lowest = 1e9f;
        for (uint32_t k = 0; k < DIRECTIONS; ++k) {
            float horizon = -1e9f;
            for (const float d: {8.0f, 20.0f, 45.0f, 100.0f, 250.0f, 600.0f}) {
                const glm::vec2 xz = top.xz + direction(k) * d;
                horizon = std::max(horizon, (calc::surface_height(xz.x, xz.y, seed) - ground - eyeHeight) / d);
            }
            if (horizon < lowest) {
                lowest = horizon;
                ahead = direction(k);
            }
        }
        const glm::dvec3 eye = {top.xz.x, ground + eyeHeight, top.xz.y};
        return SpawnPoint{eye, eye + glm::dvec3(ahead.x, -0.15, ahead.y) * 100.0};
    }
} // namespace merutilm::biome
