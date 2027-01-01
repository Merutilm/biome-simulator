//
// Created by Claude Opus 5.6 on 2026-12-26.
//

#include "RuinPlacement.hpp"
#include "GroundPlacement.hpp"
#include "TreeGenerator.hpp"
#include "terrain/Climate.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace merutilm::biome {

    namespace {
        constexpr float PI = std::numbers::pi_v<float>;
        constexpr float CHANCE = 0.5f;           // share of the grid cells that try to have a site
        constexpr float RADIUS = 11.0f;          // m
        constexpr float MAX_RELIEF = 3.4f;       // m, height difference of the ground inside a site
        constexpr float EXPOSED = 3.3f;          // m, the standing stones above the highest ground of the site

        uint32_t hash32(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        float unit(const uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        /** The hewn stones by their name in defaultSpecies(). */
        size_t stoneSpecies(const char *name) {
            const auto &species = defaultSpecies();
            const auto found = std::ranges::find_if(species, [name](const TreeSpecies &s) { return s.name == name; });
            return static_cast<size_t>(found - species.begin());
        }

        struct Stones {
            size_t menhir = stoneSpecies("선돌"), lintel = stoneSpecies("덮개돌"), column = stoneSpecies("돌기둥");
            size_t brokenColumn = stoneSpecies("부러진 돌기둥"), block = stoneSpecies("석재");
        };

        const Stones &stones() {
            static const Stones STONES;
            return STONES;
        }

        /** Adds the stones of a site to a list, in the frame of the site (x along its axis). */
        class SiteBuilder {
            const RuinSite &site;
            uint32_t seed;
            std::vector<Plant> &out;
            uint32_t random;

            // Plant::snow, Plant::frozen of all its stones
            uint8_t snow = 0;
            bool frozen = false;

        public:
            SiteBuilder(const RuinSite &site, const uint32_t seed, std::vector<Plant> &out) :
                site(site), seed(seed), out(out), random(site.hash) {
                const glm::vec2 xz = site.centre;
                const calc::TerrainColumn column = calc::terrain_column(xz, seed);

                // of the drawn ground, which the noise moves by metres: where the snow begins the stones are as white as what they stand on
                const float surface = calc::surface_height(column, seed);
                const BiomeSample there = climate::sample(climate::climate_column(xz, seed), surface, 1.0f, column.water);
                snow = static_cast<uint8_t>(127.0f * climate::snow_load(there, {xz.x, surface, xz.y}, 1.0f, column.water.heat) + 0.5f);
                frozen = there.temperature < climate::SNOWFALL;
            }

            /** 0 .. 1 */
            float next() {
                random = hash32(random + 0x9E3779B9u);
                return unit(random);
            }

            /** A stone whose foot is at the height y. yaw: in the frame of the site. */
            void add(const size_t species, const glm::vec2 local, const double y, const float yaw) {
                const float c = std::cos(site.yaw), s = std::sin(site.yaw);
                const glm::dvec2 xz = site.centre + glm::dvec2(c * local.x + s * local.y, -s * local.x + c * local.y);
                const float tint = 0.9f + 0.2f * next();
                out.push_back({.position = {xz.x, y, xz.y},
                               .yaw = site.yaw + yaw,
                               .tint = tint,
                               .species = static_cast<uint16_t>(species),
                               .variant = static_cast<uint8_t>(std::min(next() * 4.0f, 3.0f)),
                               .snow = snow,
                               .frozen = frozen});
                touchGround(out.back());
            }

            /** A stone that reaches up to the common height, its foot in the ground. */
            void stand(const size_t species, const glm::vec2 local, const float yaw) {
                add(species, local, site.top - defaultSpecies()[species].height.x, yaw);
            }

            /** A stone lying on the ground, sunk a little. */
            void lie(const size_t species, const glm::vec2 local, const float yaw) {
                const float c = std::cos(site.yaw), s = std::sin(site.yaw);
                const glm::vec2 xz = glm::vec2(site.centre) + glm::vec2(c * local.x + s * local.y, -s * local.x + c * local.y);
                add(species, local, calc::surface_height(xz.x, xz.y, seed) - 0.2, yaw);
            }

            /** A lintel across the tops of two standing stones. */
            void bridge(const glm::vec2 a, const glm::vec2 b) {
                add(stones().lintel, (a + b) * 0.5f, site.top - 0.05, std::atan2(a.y - b.y, b.x - a.x));
            }

        private:
            /** The soil at the foot of a stone, unless it lies on others. */
            void touchGround(Plant &stone) const {
                const glm::vec2 xz = {static_cast<float>(stone.position.x), static_cast<float>(stone.position.z)};
                const calc::TerrainColumn column = calc::terrain_column(xz, seed);
                const float ground = calc::surface_height(column, seed);
                if (stone.position.y > ground + 0.3f) return;
                stone.slope = glm::vec2(calc::surface_height(xz.x + 1.5f, xz.y, seed) - ground, calc::surface_height(xz.x, xz.y + 1.5f, seed) - ground) / 1.5f;
                stone.ground = static_cast<float>(ground - stone.position.y);
                stone.soil = groundSoil(climate::sample(climate::climate_column(xz, seed), ground, 1.0f / std::sqrt(1.0f + glm::dot(stone.slope, stone.slope)), column.water));
            }
        };

        /** Standing stones in a ring, a lintel over every second gap whose stones are both left, an altar in the middle. */
        void buildCircle(SiteBuilder &builder, const float radius) {
            constexpr uint32_t COUNT = 12;
            const auto position = [radius](const uint32_t i) {
                const float a = 2.0f * PI * static_cast<float>(i) / COUNT;
                return glm::vec2(std::cos(a), std::sin(a)) * (radius - 1.5f);
            };
            const auto along = [&position](const uint32_t i) { // the broad side faces the middle
                const glm::vec2 p = position(i);
                return std::atan2(-p.x, -p.y);
            };
            bool left[COUNT];
            for (uint32_t i = 0; i < COUNT; ++i) {
                left[i] = builder.next() > 0.22f;
                if (left[i]) {
                    builder.stand(stones().menhir, position(i), along(i));
                } else if (builder.next() < 0.6f) {
                    builder.lie(stones().block, position(i) * 0.85f, builder.next() * 2.0f * PI);
                }
            }
            for (uint32_t i = 0; i < COUNT; i += 2) {
                if (left[i] && left[i + 1]) builder.bridge(position(i), position(i + 1));
            }
            builder.lie(stones().block, {0, 0}, 0);
        }

        /** Two rows of columns with beams along them, some broken, and what has fallen off in between. */
        void buildTemple(SiteBuilder &builder) {
            constexpr uint32_t COUNT = 5;
            constexpr float SPACING = 3.4f, HALF_WIDTH = 3.6f;
            for (const float side: {-1.0f, 1.0f}) {
                bool whole[COUNT];
                const auto position = [side](const uint32_t i) {
                    return glm::vec2((static_cast<float>(i) - (COUNT - 1) * 0.5f) * SPACING, side * HALF_WIDTH);
                };
                for (uint32_t i = 0; i < COUNT; ++i) {
                    const float fate = builder.next();
                    whole[i] = fate > 0.35f;
                    if (whole[i]) {
                        builder.stand(stones().column, position(i), 0);
                    } else if (fate > 0.08f) {
                        builder.lie(stones().brokenColumn, position(i), builder.next() * 2.0f * PI);
                    }
                }
                for (uint32_t i = 0; i + 1 < COUNT; ++i) {
                    if (whole[i] && whole[i + 1] && builder.next() < 0.7f) builder.bridge(position(i), position(i + 1));
                }
            }
            for (uint32_t i = 0; i < 9; ++i) {
                const float x = (builder.next() - 0.5f) * 17.0f, z = (builder.next() - 0.5f) * 12.0f;
                builder.lie(stones().block, {x, z}, builder.next() * 2.0f * PI);
            }
        }

        /**
         * Height difference of the ground in a circle, highest: of the ground there. Gives up (no value) where it exceeds
         * limit and where it is wet.
         */
        std::optional<float> relief(const uint32_t seed, const glm::vec2 centre, const float radius, const float limit,
                                    float &highest) {
            constexpr uint32_t SAMPLES = 13;
            float low = 1e9f, high = -1e9f;
            bool fits = true;
            for (uint32_t i = 0; i < SAMPLES && fits; ++i) { // the middle, then two rings of six
                const float a = 2.0f * PI * static_cast<float>(i) / 6.0f, r = i == 0 ? 0.0f : radius * (i < 7 ? 0.95f : 0.5f);
                const calc::TerrainColumn column = calc::terrain_column(centre + glm::vec2(std::cos(a), std::sin(a)) * r, seed);
                const float y = calc::surface_height(column, seed);
                low = std::min(low, y);
                high = std::max(high, y);
                const bool wet = column.water.kind != calc::InlandWater::NONE && y < column.water.level + 0.6f;
                fits = !wet && column.swamp < 0.1f && low > 1.5f && high - low < limit;
            }
            highest = high;
            return fits ? std::optional(high - low) : std::nullopt;
        }

        /** The flattest of some spots of the grid cell. */
        std::optional<RuinSite> searchSite(const uint32_t seed, const glm::ivec2 gridCell) {
            constexpr uint32_t SPOTS = 24;
            uint32_t h = hash32(static_cast<uint32_t>(gridCell.x) * 0x9E3779B1u ^
                                hash32(static_cast<uint32_t>(gridCell.y) ^ seed ^ 0x52554E53u));
            if (unit(h) > CHANCE) return std::nullopt;
            std::optional<RuinSite> best;
            float flattest = MAX_RELIEF;
            for (uint32_t i = 0; i < SPOTS; ++i) {
                h = hash32(h + 0x9E3779B9u);
                const glm::dvec2 centre = (glm::dvec2(gridCell) + 0.1 + 0.8 * glm::dvec2(unit(h), unit(hash32(h)))) * RUIN_GRID;
                float highest;
                if (const auto found = relief(seed, centre, RADIUS, flattest, highest)) {
                    flattest = *found;
                    best = RuinSite{.centre = centre,
                                    .radius = RADIUS,
                                    .top = highest + EXPOSED,
                                    .yaw = unit(hash32(h ^ 3u)) * 2.0f * PI,
                                    .kind = unit(hash32(h ^ 4u)) < 0.5f ? RuinKind::CIRCLE : RuinKind::TEMPLE,
                                    .hash = hash32(h ^ 5u)};
                }
            }
            // not where nobody could have lived
            if (best && (best->top > 2600.0f || climate::temperature_sea(best->centre, seed) - 0.0065f * best->top < -6.0f)) return std::nullopt;
            return best;
        }
    } // namespace

    std::optional<RuinSite> ruinSite(const uint32_t seed, const glm::ivec2 gridCell) {
        // neighbouring placement cells ask for the same site over and over
        thread_local uint32_t lastSeed;
        thread_local glm::ivec2 lastCell;
        thread_local std::optional<std::optional<RuinSite>> last;
        if (!last || lastSeed != seed || lastCell != gridCell) {
            last = searchSite(seed, gridCell);
            lastSeed = seed;
            lastCell = gridCell;
        }
        return *last;
    }

    std::vector<RuinSite> ruinsNear(const uint32_t seed, const glm::dvec2 centre, const double reach) {
        std::vector<RuinSite> out;
        const double r = reach + RADIUS;
        const glm::ivec2 from = glm::floor((centre - r) / RUIN_GRID), to = glm::floor((centre + r) / RUIN_GRID);
        for (int32_t z = from.y; z <= to.y; ++z) {
            for (int32_t x = from.x; x <= to.x; ++x) {
                const auto site = ruinSite(seed, {x, z});
                if (site && glm::distance(site->centre, centre) < reach + site->radius) out.push_back(*site);
            }
        }
        return out;
    }

    std::vector<Plant> placeRuins(const uint32_t seed, const glm::ivec2 cell) {
        const glm::dvec2 centre = (glm::dvec2(cell) + 0.5) * PLANT_CELL;
        std::vector<Plant> out;
        for (const RuinSite &site: ruinsNear(seed, centre, PLANT_CELL * 0.7072)) {
            SiteBuilder builder(site, seed, out);
            if (site.kind == RuinKind::CIRCLE) {
                buildCircle(builder, site.radius);
            } else {
                buildTemple(builder);
            }
        }
        // a site may lie on several cells: each takes its own stones
        std::erase_if(out, [cell](const Plant &p) {
            return glm::ivec2(glm::floor(glm::dvec2(p.position.x, p.position.z) / PLANT_CELL)) != cell;
        });
        return out;
    }

    std::optional<RuinSite> findRuin(const uint32_t seed, const glm::dvec2 near) {
        const glm::ivec2 start = glm::floor(near / RUIN_GRID);
        std::optional<RuinSite> best;
        double distance = 0;
        for (int32_t ring = 0; ring < 34 && (!best || distance > (ring - 1) * RUIN_GRID); ++ring) {
            for (int32_t z = -ring; z <= ring; ++z) {
                for (int32_t x = -ring; x <= ring; x += std::abs(z) == ring ? 1 : std::max(2 * ring, 1)) {
                    const auto site = ruinSite(seed, start + glm::ivec2(x, z));
                    if (site && (!best || glm::distance(site->centre, near) < distance)) {
                        best = site;
                        distance = glm::distance(site->centre, near);
                    }
                }
            }
        }
        return best;
    }
} // namespace merutilm::biome
